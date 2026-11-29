/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/cover_download.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "third_party/fmt/include/fmt/format.h"
#include "rapidjson/document.h"
#include "xenia/base/logging.h"
#include "xenia/ui/http_fetch.h"

namespace xe {
namespace ui {

namespace {

// How long a title nobody has art for is left alone.
constexpr auto kMissRetry = std::chrono::hours(24 * 7);

std::filesystem::path MissingMarker(const std::filesystem::path& cache_dir,
                                    uint32_t title_id) {
  return cache_dir / fmt::format("{:08X}.none", title_id);
}

bool IsImage(const std::vector<uint8_t>& data) {
  if (data.size() < 1024) {
    return false;
  }
  const bool jpeg = data[0] == 0xFF && data[1] == 0xD8;
  const bool png = data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' &&
                   data[3] == 'G';
  return jpeg || png;
}

// The XboxUnity cover ids of |title_id|, best first. Empty when it has none;
// false when the lookup itself failed.
bool XboxUnityCovers(uint32_t title_id, std::vector<std::string>& ids,
                     const std::atomic<bool>* cancel) {
  HttpResponse response;
  if (!HttpGet(fmt::format("https://xboxunity.net/Resources/Lib/"
                           "CoverInfo.php?titleid={:08X}",
                           title_id),
               response, 1024 * 1024, cancel)) {
    XELOGW("Dashboard: XboxUnity cover list for {:08X} failed: {}", title_id,
           response.error);
    return false;
  }
  rapidjson::Document doc;
  doc.Parse(reinterpret_cast<const char*>(response.body.data()),
            response.body.size());
  if (doc.HasParseError() || !doc.IsObject() || !doc.HasMember("Covers") ||
      !doc["Covers"].IsArray()) {
    XELOGW("Dashboard: XboxUnity cover list for {:08X} is not JSON",
           title_id);
    return false;
  }
  struct Cover {
    std::string id;
    bool official;
    int rating;
    size_t order;
  };
  auto text = [](const rapidjson::Value& v, const char* key) -> std::string {
    if (v.HasMember(key) && v[key].IsString()) {
      return v[key].GetString();
    }
    return {};
  };
  std::vector<Cover> covers;
  for (const auto& v : doc["Covers"].GetArray()) {
    if (!v.IsObject()) {
      continue;
    }
    Cover c;
    c.id = text(v, "CoverID");
    if (c.id.empty() ||
        !std::all_of(c.id.begin(), c.id.end(),
                     [](char ch) { return ch >= '0' && ch <= '9'; })) {
      continue;
    }
    c.official = text(v, "Official") == "1";
    c.rating = std::atoi(text(v, "Rating").c_str());
    c.order = covers.size();
    covers.push_back(std::move(c));
  }
  std::stable_sort(covers.begin(), covers.end(),
                   [](const Cover& a, const Cover& b) {
                     if (a.official != b.official) {
                       return a.official;
                     }
                     return a.rating > b.rating;
                   });
  for (auto& c : covers) {
    ids.push_back(std::move(c.id));
  }
  return true;
}

bool WriteFileAtomic(const std::filesystem::path& path,
                     const std::vector<uint8_t>& data) {
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  auto temp = path;
  temp += ".part";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) {
      return false;
    }
    out.write(reinterpret_cast<const char*>(data.data()),
              std::streamsize(data.size()));
    if (!out) {
      out.close();
      std::filesystem::remove(temp, ec);
      return false;
    }
  }
  std::filesystem::rename(temp, path, ec);
  if (ec) {
    std::filesystem::remove(temp, ec);
    return false;
  }
  return true;
}

}  // namespace

std::filesystem::path DownloadedCoverPath(
    const std::filesystem::path& cache_dir, uint32_t title_id) {
  return cache_dir / fmt::format("{:08X}.jpg", title_id);
}

bool CanDownloadCover(uint32_t title_id) {
  return title_id != 0 && title_id != 0xFFFFFFFF;
}

bool CoverRecentlyMissing(const std::filesystem::path& cache_dir,
                          uint32_t title_id) {
  std::error_code ec;
  const auto when =
      std::filesystem::last_write_time(MissingMarker(cache_dir, title_id), ec);
  if (ec) {
    return false;
  }
  return std::filesystem::file_time_type::clock::now() - when < kMissRetry;
}

CoverDownload DownloadCover(const std::filesystem::path& cache_dir,
                            uint32_t title_id, int choice,
                            const std::atomic<bool>* cancel) {
  if (!CanDownloadCover(title_id) || cache_dir.empty()) {
    return CoverDownload::kNotFound;
  }
  bool failed = false;
  // Candidates in order of preference; the marketplace one last.
  std::vector<std::string> urls;
  std::vector<std::string> ids;
  if (XboxUnityCovers(title_id, ids, cancel)) {
    for (const auto& id : ids) {
      urls.push_back(fmt::format(
          "https://xboxunity.net/Resources/Lib/Cover.php?size=large&cid={}",
          id));
    }
  } else {
    failed = true;
  }
  urls.push_back(fmt::format(
      "http://download.xbox.com/content/images/"
      "66acd000-77fe-1000-9115-d802{:08x}/1033/boxartlg.jpg",
      title_id));

  // Start at the requested one and fall through to the next on a failure.
  const size_t start = size_t(std::max(choice, 0)) % urls.size();
  for (size_t n = 0; n < urls.size(); ++n) {
    if (cancel && cancel->load()) {
      return CoverDownload::kFailed;
    }
    const std::string& url = urls[(start + n) % urls.size()];
    HttpResponse response;
    if (!HttpGet(url, response, 8 * 1024 * 1024, cancel)) {
      // The marketplace answers 404 for titles it never listed.
      if (response.status != 404) {
        failed = true;
        XELOGW("Dashboard: cover download for {:08X} failed: {}", title_id,
               response.error);
      }
      continue;
    }
    if (!IsImage(response.body)) {
      continue;
    }
    if (!WriteFileAtomic(DownloadedCoverPath(cache_dir, title_id),
                         response.body)) {
      XELOGW("Dashboard: could not save the cover of {:08X}", title_id);
      return CoverDownload::kFailed;
    }
    std::error_code ec;
    std::filesystem::remove(MissingMarker(cache_dir, title_id), ec);
    XELOGI("Dashboard: downloaded a cover for {:08X} ({} bytes)", title_id,
           response.body.size());
    return CoverDownload::kSaved;
  }
  if (failed) {
    return CoverDownload::kFailed;
  }
  WriteFileAtomic(MissingMarker(cache_dir, title_id), {});
  XELOGI("Dashboard: no cover found online for {:08X}", title_id);
  return CoverDownload::kNotFound;
}

}  // namespace ui
}  // namespace xe
