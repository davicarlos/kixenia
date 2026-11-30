/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_GAME_DETAILS_H_
#define XENIA_UI_GAME_DETAILS_H_

#include <filesystem>
#include <string>

namespace xe {
namespace ui {

// What the dashboard shows on the back of a card, beyond what the library
// already records. Every field may be empty: nothing here is required, and
// the card leaves out whatever is missing.
//
// Three sources, first non-empty wins per field:
//  1. info.toml next to the game (or in a folder above it), written by the
//     user or by tools/kixenia/gerar_info_toml.py from docs/kixenia.
//  2. The STFS package itself, or the `nxeart` package a disc rip often
//     keeps beside default.xex: both carry a description and a publisher.
//  3. Nothing. XEX and ISO carry no prose.
struct GameDetails {
  // capa.jpg / capa.png / cover.jpg / cover.png, whichever is found first.
  std::filesystem::path cover_path;
  // Where info.toml was found, empty when there is none.
  std::filesystem::path info_path;

  std::string description;
  std::string genre;
  std::string players;
  std::string developer;
  std::string publisher;
  std::string year;
  // Yes, no or optional in the interface's language (info.toml may say
  // "sim", "não", "opcional" or the English words).
  std::string kinect;
  // Short emulation note, e.g. the state the docs record.
  std::string note;
};

// Looks around `game_path` (a file, or a folder for an extracted title) for
// cover art and info.toml, climbing at most a few folders so that an STFS
// container deep under Content/ still finds the art at the game's root.
// Reads package headers, so call it for one card at a time, not a whole list.
GameDetails LoadGameDetails(const std::filesystem::path& game_path);

// Folder that holds the cover or info.toml for `game_path`, or the game's own
// folder when there is neither. Where a new info.toml belongs.
std::filesystem::path GameDetailsFolder(const std::filesystem::path& game_path);

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_GAME_DETAILS_H_
