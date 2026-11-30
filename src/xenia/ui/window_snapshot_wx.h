/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_WINDOW_SNAPSHOT_WX_H_
#define XENIA_UI_WINDOW_SNAPSHOT_WX_H_

#include <filesystem>
#include <functional>

class wxDC;
class wxWindow;

namespace xe {
namespace ui {

// A window that paints itself (owner-drawn) and can paint the same picture
// into any DC, for a snapshot that doesn't depend on reading the screen.
class SnapshotSource {
 public:
  virtual ~SnapshotSource() = default;
  virtual void PaintSnapshot(wxDC& dc) = 0;
};

// Saves what the top-level window of |window| shows as a PNG, drawn by the
// window itself rather than read back from the screen, so it works where the
// desktop doesn't let programs read the screen (Wayland): the largest
// SnapshotSource in it, or else the whole window as GTK draws it.
bool SaveWindowSnapshot(wxWindow* window, const std::filesystem::path& file);

// Called on F12 anywhere in the interface, before the window with the focus
// sees the key. Returns true when it took the snapshot (the key is then
// consumed), false to let the key through (to the in-game screenshot).
void SetSnapshotKeyHandler(std::function<bool()> handler);
bool HandleSnapshotKey();

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_WINDOW_SNAPSHOT_WX_H_
