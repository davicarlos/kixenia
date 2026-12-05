/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_HTTP_FETCH_H_
#define XENIA_UI_HTTP_FETCH_H_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace xe {
namespace ui {

struct HttpResponse {
  // 0 when no response came at all.
  int status = 0;
  std::vector<uint8_t> body;
  // Why it failed, for the log; empty on success.
  std::string error;
};

// A blocking GET over HTTP or HTTPS that follows redirects, for small
// downloads such as box art. Gives up past |max_bytes|, after about 20
// seconds, or soon after |cancel| turns true. True on a 2xx answer.
//
// libcurl is loaded at run time on Linux and macOS (no build dependency);
// WinHTTP serves Windows.
bool HttpGet(const std::string& url, HttpResponse& response,
             size_t max_bytes = 8 * 1024 * 1024,
             const std::atomic<bool>* cancel = nullptr);

// Reports |received| of |total| bytes; |total| is 0 when the server didn't
// say. Called on the downloading thread.
using HttpProgress = std::function<void(uint64_t received, uint64_t total)>;

// A blocking GET of a large file straight into |path|, which is replaced.
// Follows redirects; no overall time limit, but gives up when the transfer
// stalls for about 30 seconds or soon after |cancel| turns true. On failure
// |path| is removed and |error| says why, for the log.
bool HttpDownloadToFile(const std::string& url,
                        const std::filesystem::path& path, std::string& error,
                        const HttpProgress& progress = {},
                        const std::atomic<bool>* cancel = nullptr);

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_HTTP_FETCH_H_
