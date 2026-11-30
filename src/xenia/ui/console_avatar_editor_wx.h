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
#include <functional>
#include <memory>
#include <vector>

#include <wx/dialog.h>

namespace xe {
namespace ui {

class ConsoleAvatarModel;
class ConsoleAvatarEditorCanvas;

// A controller as the editor reads it: the buttons (the XInput bits), the
// triggers (0-255) and the left stick.
struct AvatarEditorPad {
  uint16_t buttons = 0;
  uint8_t left_trigger = 0, right_trigger = 0;
  int16_t thumb_lx = 0, thumb_ly = 0;
};

// An avatar award the profile's games define, as the editor sees it: the
// awards it can wear (earned and installed) are listed with the parts; one
// worn but not earned comes off when the avatar is saved.
struct AvatarEditorAward {
  std::array<uint8_t, 16> asset_id = {};
  wxString name;  // the award's
  wxString game;  // the title's that gives it
  bool earned = false;
  bool installed = false;  // its item is on the console: it can be drawn
};

// A saved outfit: a whole avatar manifest under a name, as the console's
// editor keeps them (kernel/xam/avatar_outfits.h).
struct AvatarEditorOutfit {
  wxString name;
  std::vector<uint8_t> manifest;
};

// Where the editor keeps the profile's outfits; without |list| it offers
// none. |remove| takes an index into what |list| returned last.
struct AvatarEditorOutfits {
  std::function<std::vector<AvatarEditorOutfit>()> list;
  std::function<bool(const wxString& name,
                     const std::vector<uint8_t>& manifest)>
      save;
  std::function<bool(size_t index)> remove;
};

// Edits a profile's console avatar (its 1000-byte manifest) with the flow of
// the console's avatar editor: a main menu (features, style, a new avatar,
// save and exit), its submenus, pages of parts and colours that the avatar
// tries on as each is focused and keeps when chosen, the body size, and a
// camera that goes where each screen looks. It fills the window it opens
// over and is driven by a controller, the keyboard or the mouse; what it
// draws is the emulator's own. The parts and their names come from the
// user's AvatarAssetPack through the emulated xam. Works on a copy: the
// caller saves manifest() when ShowModal() returns wxID_OK. Builds avatars
// in guest memory, so it must not be open while a title runs.
class ConsoleAvatarEditorDialog : public wxDialog {
 public:
  // |poll_pad| reads the first controller; false when there's none.
  ConsoleAvatarEditorDialog(wxWindow* parent, const wxString& player_name,
                            const std::vector<uint8_t>& manifest,
                            const std::filesystem::path& asset_pack,
                            uint32_t language,
                            std::vector<AvatarEditorAward> awards,
                            std::function<bool(AvatarEditorPad*)> poll_pad,
                            AvatarEditorOutfits outfits = {});
  ~ConsoleAvatarEditorDialog() override;

  const std::vector<uint8_t>& manifest() const;
  // The avatar as last built, for the caller to show without building it
  // again; null if it couldn't be built.
  std::shared_ptr<const ConsoleAvatarModel> model() const;

 private:
  ConsoleAvatarEditorCanvas* canvas_ = nullptr;
};

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_CONSOLE_AVATAR_EDITOR_WX_H_
