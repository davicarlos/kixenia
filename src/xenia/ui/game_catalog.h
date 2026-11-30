/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_GAME_CATALOG_H_
#define XENIA_UI_GAME_CATALOG_H_

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace xe {
namespace ui {

struct GameDetails;

// What the Xbox 360 marketplace catalog (catalog.xboxlive.com, the service
// the console's own marketplace and Aurora ask) says about a title, in
// Brazilian Portuguese where it has the text. Kept under |cache_dir| as
// <TITLEID>.txt, so each title is asked once.
struct CatalogInfo {
  // The marketplace's genres ("Luta", "Ação e Aventura"...), plus "Kinect"
  // for titles in its Kinect category and "Homebrew" for ones it doesn't
  // know whose title id isn't a licensed publisher's.
  std::vector<std::string> genres;
  bool kinect = false;
  std::string developer;
  std::string publisher;
  std::string year;
  // Most players on one console and online, 0 when the catalog doesn't say;
  // put into words in the interface's language when shown.
  int players_local = 0;
  int players_online = 0;
  std::string description;
};

// The cached answer for |title_id|; none when it was never fetched.
std::optional<CatalogInfo> LoadCatalogInfo(
    const std::filesystem::path& cache_dir, uint32_t title_id);

// True when a fetch is worth trying: no cached answer and no failed lookup
// in the last day.
bool CatalogInfoWanted(const std::filesystem::path& cache_dir,
                       uint32_t title_id);

// Asks the catalog and caches the answer, found or not. False when the
// network or the server failed. Blocks for up to 20 seconds: run it off the
// UI thread.
bool FetchCatalogInfo(const std::filesystem::path& cache_dir,
                      uint32_t title_id,
                      const std::atomic<bool>* cancel = nullptr);

// Fills the fields of |details| that its own sources left empty.
void MergeCatalogInfo(GameDetails& details, const CatalogInfo& info);

// The genres as one line, "Luta · Kinect".
std::string JoinGenres(const std::vector<std::string>& genres);

// A genre's short name for tabs and one-line labels ("Esportes" for
// "Esportes e Recreação"); unknown names come back as they are.
std::string ShortGenre(const std::string& genre);
// The same for each genre of a joined line.
std::string ShortGenres(const std::string& joined);

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_GAME_CATALOG_H_
