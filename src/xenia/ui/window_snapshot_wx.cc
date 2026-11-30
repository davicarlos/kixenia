/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/window_snapshot_wx.h"

#include <system_error>

#include <wx/bitmap.h>
#include <wx/dcclient.h>
#include <wx/dcmemory.h>
#include <wx/image.h>
#include <wx/toplevel.h>
#include <wx/window.h>

#include "xenia/base/filesystem.h"
#include "xenia/base/platform.h"

#if XE_PLATFORM_LINUX
#include <gtk/gtk.h>
#endif

namespace xe {
namespace ui {

namespace {
std::function<bool()>& SnapshotHandler() {
  static std::function<bool()> handler;
  return handler;
}

// The largest shown SnapshotSource under |window|, itself included.
wxWindow* FindSource(wxWindow* window, int* best_area) {
  wxWindow* best = nullptr;
  if (!window->IsShown()) {
    return nullptr;
  }
  if (dynamic_cast<SnapshotSource*>(window)) {
    const wxSize size = window->GetClientSize();
    if (size.x * size.y > *best_area) {
      *best_area = size.x * size.y;
      best = window;
    }
  }
  for (wxWindow* child : window->GetChildren()) {
    if (child->IsTopLevel()) {
      continue;
    }
    if (wxWindow* found = FindSource(child, best_area)) {
      best = found;
    }
  }
  return best;
}
}  // namespace

bool SaveWindowSnapshot(wxWindow* window, const std::filesystem::path& file) {
  if (!window) {
    return false;
  }
  wxWindow* top = wxGetTopLevelParent(window);
  if (!top) {
    top = window;
  }
  std::error_code ec;
  std::filesystem::create_directories(file.parent_path(), ec);
  int area = 0;
  if (wxWindow* found = FindSource(top, &area)) {
    const wxSize size = found->GetClientSize();
    wxBitmap bitmap(size, 32);
    {
      wxMemoryDC dc(bitmap);
      dynamic_cast<SnapshotSource*>(found)->PaintSnapshot(dc);
    }
    return bitmap.ConvertToImage().SaveFile(
        wxString::FromUTF8(xe::path_to_utf8(file)), wxBITMAP_TYPE_PNG);
  }
#if XE_PLATFORM_LINUX
  // GTK draws the whole widget tree into an image surface; the windows that
  // paint themselves (the dashboard, the avatar views) paint into it too.
  GtkWidget* widget = static_cast<GtkWidget*>(top->GetHandle());
  if (!widget || !gtk_widget_get_realized(widget)) {
    return false;
  }
  const int w = gtk_widget_get_allocated_width(widget);
  const int h = gtk_widget_get_allocated_height(widget);
  if (w <= 0 || h <= 0) {
    return false;
  }
  cairo_surface_t* surface =
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
  cairo_t* cr = cairo_create(surface);
  gtk_widget_draw(widget, cr);
  cairo_destroy(cr);
  cairo_surface_flush(surface);
  const bool ok = cairo_surface_write_to_png(
                      surface, xe::path_to_utf8(file).c_str()) ==
                  CAIRO_STATUS_SUCCESS;
  cairo_surface_destroy(surface);
  return ok;
#else
  const wxSize size = top->GetClientSize();
  if (size.x <= 0 || size.y <= 0) {
    return false;
  }
  wxBitmap bitmap(size);
  {
    wxClientDC source(top);
    wxMemoryDC target(bitmap);
    target.Blit(0, 0, size.x, size.y, &source, 0, 0);
  }
  return bitmap.ConvertToImage().SaveFile(
      wxString::FromUTF8(xe::path_to_utf8(file)), wxBITMAP_TYPE_PNG);
#endif
}

void SetSnapshotKeyHandler(std::function<bool()> handler) {
  SnapshotHandler() = std::move(handler);
}

bool HandleSnapshotKey() {
  const auto& handler = SnapshotHandler();
  return handler && handler();
}

}  // namespace ui
}  // namespace xe
