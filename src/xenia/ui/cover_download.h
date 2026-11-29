/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_COVER_DOWNLOAD_H_
#define XENIA_UI_COVER_DOWNLOAD_H_

#include <atomic>
#include <cstdint>
#include <filesystem>

namespace xe {
namespace ui {

// Box art fetched from the network for games that have no cover file of
// their own, from the same places Aurora gets it:
//  1. XboxUnity's case scans (front, spine and back in one 900x600 image),
//     official ones first, then by rating;
//  2. the Xbox 360 marketplace's front cover (219x300), for titles XboxUnity
//     doesn't know.
// Kept under |cache_dir| as <TITLEID>.jpg, so each title is fetched once.

// Where the downloaded cover of |title_id| is kept, whether or not it is
// there yet.
std::filesystem::path DownloadedCoverPath(
    const std::filesystem::path& cache_dir, uint32_t title_id);

// Whether |title_id| can be looked up at all: 0 and FFFFFFFF are not real
// titles (XboxUnity answers 0 with whatever was uploaded last).
bool CanDownloadCover(uint32_t title_id);

// True when a lookup found nothing for |title_id| in the last few days, so
// asking again would only find nothing again.
bool CoverRecentlyMissing(const std::filesystem::path& cache_dir,
                          uint32_t title_id);

enum class CoverDownload {
  kSaved,
  // No source has art for this title; remembered for a few days.
  kNotFound,
  // The network or a server failed; worth trying again next time.
  kFailed,
};

// Fetches cover number |choice| of the title (0 is the best one; later ones
// go down the list and wrap around, for "another cover") and saves it over
// any earlier download. Blocks for up to a minute: run it off the UI thread.
CoverDownload DownloadCover(const std::filesystem::path& cache_dir,
                            uint32_t title_id, int choice,
                            const std::atomic<bool>* cancel = nullptr);

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_COVER_DOWNLOAD_H_
