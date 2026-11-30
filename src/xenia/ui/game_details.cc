/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/game_details.h"

#include <array>
#include <system_error>

#include "third_party/tomlplusplus/toml.hpp"
#include "xenia/base/filesystem.h"
#include "xenia/base/i18n.h"
#include "xenia/base/logging.h"
#include "xenia/base/string_util.h"
#include "xenia/base/utf8.h"
#include "xenia/vfs/stfs_metadata.h"

namespace xe {
namespace ui {

namespace {

// An STFS title sits at <game>/Content/0000000000000000/<title>/<type>/<file>,
// four folders below the game's own.
constexpr int kMaxClimb = 5;

constexpr std::array<const char*, 4> kCoverNames = {"capa.jpg", "capa.png",
                                                    "cover.jpg", "cover.png"};

bool IsFile(const std::filesystem::path& path) {
  std::error_code ec;
  return std::filesystem::is_regular_file(path, ec);
}

std::filesystem::path StartFolder(const std::filesystem::path& game_path) {
  std::error_code ec;
  if (std::filesystem::is_directory(game_path, ec)) {
    return game_path;
  }
  return game_path.parent_path();
}

// Visits the start folder and up to kMaxClimb parents, stopping when `visit`
// returns true.
template <typename F>
void Climb(const std::filesystem::path& game_path, F&& visit) {
  auto dir = StartFolder(game_path);
  for (int i = 0; i <= kMaxClimb && !dir.empty(); ++i) {
    if (visit(dir)) {
      return;
    }
    auto parent = dir.parent_path();
    if (parent == dir) {
      return;
    }
    dir = std::move(parent);
  }
}

void ReadString(const toml::table& tbl, const char* key, std::string& out) {
  if (!out.empty()) {
    return;
  }
  if (auto v = tbl[key].value<std::string>()) {
    out = *v;
  } else if (auto i = tbl[key].value<int64_t>()) {
    out = std::to_string(*i);
  } else if (auto b = tbl[key].value<bool>()) {
    out = *b ? XE_TR("Yes") : XE_TR("No");
  }
}

void ReadInfoToml(const std::filesystem::path& path, GameDetails& details) {
  toml::table tbl;
  try {
    tbl = toml::parse_file(xe::path_to_utf8(path));
  } catch (const toml::parse_error& e) {
    XELOGW("Dashboard: could not parse {}: {}",
           xe::strip_pii(xe::path_to_utf8(path)),
           e.description());
    return;
  }
  // Portuguese keys first: the generator writes them. English ones are
  // accepted for hand-written files.
  ReadString(tbl, "descricao", details.description);
  ReadString(tbl, "description", details.description);
  ReadString(tbl, "genero", details.genre);
  ReadString(tbl, "genre", details.genre);
  ReadString(tbl, "jogadores", details.players);
  ReadString(tbl, "players", details.players);
  ReadString(tbl, "desenvolvedora", details.developer);
  ReadString(tbl, "developer", details.developer);
  ReadString(tbl, "editora", details.publisher);
  ReadString(tbl, "publisher", details.publisher);
  ReadString(tbl, "ano", details.year);
  ReadString(tbl, "year", details.year);
  ReadString(tbl, "kinect", details.kinect);
  ReadString(tbl, "nota", details.note);
  ReadString(tbl, "note", details.note);
}

void ReadPackage(const std::filesystem::path& path, GameDetails& details) {
  auto m = vfs::ExtractStfsMetadata(path);
  if (!m) {
    return;
  }
  // The dashboard art package of a disc rip describes itself, not the game.
  if (m->description.rfind("New Xbox Experience", 0) == 0) {
    m->description.clear();
  }
  if (details.description.empty()) {
    details.description = m->description;
  }
  if (details.publisher.empty()) {
    details.publisher = m->publisher;
  }
}

bool IsLooseImage(const std::filesystem::path& path) {
  const auto ext = xe::utf8::lower_ascii(xe::path_to_utf8(path.extension()));
  return ext == ".xex" || ext == ".iso" || ext == ".xbe" || ext == ".zar";
}

}  // namespace

std::filesystem::path GameDetailsFolder(
    const std::filesystem::path& game_path) {
  std::filesystem::path found;
  Climb(game_path, [&](const std::filesystem::path& dir) {
    if (IsFile(dir / "info.toml")) {
      found = dir;
      return true;
    }
    for (const char* name : kCoverNames) {
      if (IsFile(dir / name)) {
        found = dir;
        return true;
      }
    }
    return false;
  });
  return found.empty() ? StartFolder(game_path) : found;
}

GameDetails LoadGameDetails(const std::filesystem::path& game_path) {
  GameDetails details;
  if (game_path.empty()) {
    return details;
  }

  Climb(game_path, [&](const std::filesystem::path& dir) {
    if (details.cover_path.empty()) {
      for (const char* name : kCoverNames) {
        if (IsFile(dir / name)) {
          details.cover_path = dir / name;
          break;
        }
      }
    }
    if (details.info_path.empty() && IsFile(dir / "info.toml")) {
      details.info_path = dir / "info.toml";
    }
    return !details.cover_path.empty() && !details.info_path.empty();
  });

  if (!details.info_path.empty()) {
    ReadInfoToml(details.info_path, details);
  }

  if (!IsFile(game_path)) {
    return details;
  }
  if (!IsLooseImage(game_path)) {
    ReadPackage(game_path, details);
  } else {
    const auto nxeart = game_path.parent_path() / "nxeart";
    if (IsFile(nxeart)) {
      ReadPackage(nxeart, details);
    }
  }
  return details;
}

}  // namespace ui
}  // namespace xe
