/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_SYSTEM_UPDATE_INSTALLER_WX_H_
#define XENIA_UI_SYSTEM_UPDATE_INSTALLER_WX_H_

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

class wxWindow;

namespace xe {
namespace ui {

// Installs the Xbox 360 system update (2.0.17559) some titles load system
// images from (dash.ExtraAVCodecs.xex...), as the redist installer does for
// runtime DLLs: asks once, downloads it or takes a copy on this PC, checks it
// and extracts it into the emulator's own folder.

// Whether the prompt may be shown: false once the user said no
// (system_update_offer_install).
bool SystemUpdateInstallOffered();

// Asks the user, on the UI thread, to install the system update a title needs
// |missing_name| from, and installs it as <install_root>/$SystemUpdate.
// Returns that folder, or empty when declined, cancelled or failed (errors are
// shown). A "not now" is remembered in the config.
std::filesystem::path PromptAndInstallSystemUpdate(
    wxWindow* parent, const std::filesystem::path& install_root,
    std::string_view missing_name);

// The pieces of the install, usable without UI. |progress| gets bytes done
// and the total; |cancel| stops the work. On failure |error| says why, for
// the log.
using SystemUpdateProgress = std::function<void(uint64_t done, uint64_t total)>;

// Whether |folder| is an extracted system update (holds the marker file).
bool IsSystemUpdateFolder(const std::filesystem::path& folder);

// The $SystemUpdate folder inside |folder| when it holds one, else |folder|
// itself when it's one, else empty.
std::filesystem::path FindSystemUpdateFolder(const std::filesystem::path& folder);

// Whether |zip| holds the system update; |prefix| gets its folder inside the
// archive ("$SystemUpdate/").
bool ZipHasSystemUpdate(const std::filesystem::path& zip, std::string* prefix,
                        std::string& error);

// Checks the archive's SHA-256 against the pinned 17559 one.
bool VerifySystemUpdateZip(const std::filesystem::path& zip,
                           const SystemUpdateProgress& progress,
                           const std::atomic<bool>* cancel, std::string& error);

// Extracts the system update in |zip| (or copies the |folder|) to
// <install_root>/$SystemUpdate, replacing an older one, and returns it.
std::filesystem::path ExtractSystemUpdateZip(
    const std::filesystem::path& zip, const std::filesystem::path& install_root,
    const SystemUpdateProgress& progress, const std::atomic<bool>* cancel,
    std::string& error);
std::filesystem::path CopySystemUpdateFolder(
    const std::filesystem::path& folder,
    const std::filesystem::path& install_root,
    const SystemUpdateProgress& progress, const std::atomic<bool>* cancel,
    std::string& error);

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_SYSTEM_UPDATE_INSTALLER_WX_H_
