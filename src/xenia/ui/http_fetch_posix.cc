/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/http_fetch.h"

#include <dlfcn.h>

#include <cstdio>
#include <mutex>
#include <system_error>

namespace xe {
namespace ui {

namespace {

// The few pieces of curl.h used here. These values are part of libcurl's
// stable ABI (curl/curl.h: CURLOPTTYPE_LONG 0, _OBJECTPOINT 10000,
// _FUNCTIONPOINT 20000; CURLINFO_LONG 0x200000).
using CURL = void;
constexpr int kOptWriteData = 10001;
constexpr int kOptUrl = 10002;
constexpr int kOptTimeout = 13;
constexpr int kOptLowSpeedLimit = 19;
constexpr int kOptLowSpeedTime = 20;
constexpr int kOptUserAgent = 10018;
constexpr int kOptWriteFunction = 20011;
constexpr int kOptNoProgress = 43;
constexpr int kOptFollowLocation = 52;
constexpr int kOptXferInfoData = 10057;
constexpr int kOptMaxRedirs = 68;
constexpr int kOptConnectTimeout = 78;
constexpr int kOptNoSignal = 99;
constexpr int kOptXferInfoFunction = 20219;
constexpr int kOptProtocolsStr = 10318;
constexpr int kInfoResponseCode = 0x200000 + 2;
constexpr long kGlobalDefault = 3;

struct Curl {
  bool ok = false;
  int (*global_init)(long) = nullptr;
  CURL* (*easy_init)() = nullptr;
  int (*easy_setopt)(CURL*, int, ...) = nullptr;
  int (*easy_perform)(CURL*) = nullptr;
  int (*easy_getinfo)(CURL*, int, ...) = nullptr;
  void (*easy_cleanup)(CURL*) = nullptr;
  const char* (*easy_strerror)(int) = nullptr;
};

const Curl& LoadCurl() {
  static Curl curl;
  static std::once_flag once;
  std::call_once(once, []() {
#if defined(__APPLE__)
    const char* names[] = {"libcurl.4.dylib", "libcurl.dylib"};
#else
    const char* names[] = {"libcurl.so.4", "libcurl-gnutls.so.4",
                           "libcurl.so"};
#endif
    void* lib = nullptr;
    for (const char* name : names) {
      lib = dlopen(name, RTLD_NOW | RTLD_LOCAL);
      if (lib) {
        break;
      }
    }
    if (!lib) {
      return;
    }
    // Never unloaded: libcurl keeps global state until exit.
    curl.global_init = reinterpret_cast<decltype(curl.global_init)>(
        dlsym(lib, "curl_global_init"));
    curl.easy_init = reinterpret_cast<decltype(curl.easy_init)>(
        dlsym(lib, "curl_easy_init"));
    curl.easy_setopt = reinterpret_cast<decltype(curl.easy_setopt)>(
        dlsym(lib, "curl_easy_setopt"));
    curl.easy_perform = reinterpret_cast<decltype(curl.easy_perform)>(
        dlsym(lib, "curl_easy_perform"));
    curl.easy_getinfo = reinterpret_cast<decltype(curl.easy_getinfo)>(
        dlsym(lib, "curl_easy_getinfo"));
    curl.easy_cleanup = reinterpret_cast<decltype(curl.easy_cleanup)>(
        dlsym(lib, "curl_easy_cleanup"));
    curl.easy_strerror = reinterpret_cast<decltype(curl.easy_strerror)>(
        dlsym(lib, "curl_easy_strerror"));
    curl.ok = curl.global_init && curl.easy_init && curl.easy_setopt &&
              curl.easy_perform && curl.easy_getinfo && curl.easy_cleanup &&
              curl.easy_strerror && curl.global_init(kGlobalDefault) == 0;
  });
  return curl;
}

struct Transfer {
  HttpResponse* response;
  size_t max_bytes;
  const std::atomic<bool>* cancel;
  bool too_big = false;
};

size_t OnWrite(char* data, size_t size, size_t count, void* user) {
  auto* t = static_cast<Transfer*>(user);
  const size_t n = size * count;
  if (t->response->body.size() + n > t->max_bytes) {
    t->too_big = true;
    return 0;  // aborts the transfer
  }
  t->response->body.insert(t->response->body.end(),
                           reinterpret_cast<uint8_t*>(data),
                           reinterpret_cast<uint8_t*>(data) + n);
  return n;
}

int OnProgress(void* user, int64_t, int64_t, int64_t, int64_t) {
  auto* t = static_cast<Transfer*>(user);
  return t->cancel && t->cancel->load() ? 1 : 0;
}

struct FileTransfer {
  std::FILE* file;
  const HttpProgress* progress;
  const std::atomic<bool>* cancel;
  bool write_failed = false;
};

size_t OnFileWrite(char* data, size_t size, size_t count, void* user) {
  auto* t = static_cast<FileTransfer*>(user);
  const size_t n = size * count;
  if (std::fwrite(data, 1, n, t->file) != n) {
    t->write_failed = true;
    return 0;  // aborts the transfer
  }
  return n;
}

int OnFileProgress(void* user, int64_t total, int64_t now, int64_t, int64_t) {
  auto* t = static_cast<FileTransfer*>(user);
  if (t->cancel && t->cancel->load()) {
    return 1;
  }
  if (t->progress && *t->progress) {
    (*t->progress)(uint64_t(now), uint64_t(total));
  }
  return 0;
}

}  // namespace

bool HttpGet(const std::string& url, HttpResponse& response, size_t max_bytes,
             const std::atomic<bool>* cancel) {
  response = {};
  const Curl& curl = LoadCurl();
  if (!curl.ok) {
    response.error = "libcurl is not available";
    return false;
  }
  CURL* handle = curl.easy_init();
  if (!handle) {
    response.error = "curl_easy_init failed";
    return false;
  }
  Transfer transfer{&response, max_bytes, cancel};
  curl.easy_setopt(handle, kOptUrl, url.c_str());
  curl.easy_setopt(handle, kOptUserAgent, "Kixenia");
  curl.easy_setopt(handle, kOptFollowLocation, 1L);
  curl.easy_setopt(handle, kOptMaxRedirs, 5L);
  // Older libcurl lacks the option; redirects then stay on any protocol
  // curl was built with, which is still only what the URL scheme allows.
  curl.easy_setopt(handle, kOptProtocolsStr, "http,https");
  curl.easy_setopt(handle, kOptConnectTimeout, 10L);
  curl.easy_setopt(handle, kOptTimeout, 20L);
  // No SIGALRM from the resolver: this runs on a worker thread.
  curl.easy_setopt(handle, kOptNoSignal, 1L);
  curl.easy_setopt(handle, kOptWriteFunction, &OnWrite);
  curl.easy_setopt(handle, kOptWriteData, &transfer);
  curl.easy_setopt(handle, kOptNoProgress, 0L);
  curl.easy_setopt(handle, kOptXferInfoFunction, &OnProgress);
  curl.easy_setopt(handle, kOptXferInfoData, &transfer);

  const int code = curl.easy_perform(handle);
  long status = 0;
  curl.easy_getinfo(handle, kInfoResponseCode, &status);
  response.status = int(status);
  if (code != 0) {
    response.error = transfer.too_big ? "response too large"
                                      : curl.easy_strerror(code);
  } else if (status < 200 || status >= 300) {
    response.error = "HTTP " + std::to_string(status);
  }
  curl.easy_cleanup(handle);
  return response.error.empty();
}

bool HttpDownloadToFile(const std::string& url,
                        const std::filesystem::path& path, std::string& error,
                        const HttpProgress& progress,
                        const std::atomic<bool>* cancel) {
  error.clear();
  const Curl& curl = LoadCurl();
  if (!curl.ok) {
    error = "libcurl is not available";
    return false;
  }
  std::FILE* file = std::fopen(path.c_str(), "wb");
  if (!file) {
    error = "can't create the file";
    return false;
  }
  CURL* handle = curl.easy_init();
  if (!handle) {
    std::fclose(file);
    std::error_code ec;
    std::filesystem::remove(path, ec);
    error = "curl_easy_init failed";
    return false;
  }
  FileTransfer transfer{file, &progress, cancel};
  curl.easy_setopt(handle, kOptUrl, url.c_str());
  curl.easy_setopt(handle, kOptUserAgent, "Kixenia");
  curl.easy_setopt(handle, kOptFollowLocation, 1L);
  curl.easy_setopt(handle, kOptMaxRedirs, 10L);
  curl.easy_setopt(handle, kOptProtocolsStr, "http,https");
  curl.easy_setopt(handle, kOptConnectTimeout, 15L);
  // No overall limit for a big file; below 1 KB/s for 30 s is a stall.
  curl.easy_setopt(handle, kOptLowSpeedLimit, 1024L);
  curl.easy_setopt(handle, kOptLowSpeedTime, 30L);
  curl.easy_setopt(handle, kOptNoSignal, 1L);
  curl.easy_setopt(handle, kOptWriteFunction, &OnFileWrite);
  curl.easy_setopt(handle, kOptWriteData, &transfer);
  curl.easy_setopt(handle, kOptNoProgress, 0L);
  curl.easy_setopt(handle, kOptXferInfoFunction, &OnFileProgress);
  curl.easy_setopt(handle, kOptXferInfoData, &transfer);

  const int code = curl.easy_perform(handle);
  long status = 0;
  curl.easy_getinfo(handle, kInfoResponseCode, &status);
  if (code != 0) {
    error = transfer.write_failed ? "can't write the file"
            : cancel && cancel->load() ? "cancelled"
                                       : curl.easy_strerror(code);
  } else if (status < 200 || status >= 300) {
    error = "HTTP " + std::to_string(status);
  }
  curl.easy_cleanup(handle);
  if (std::fclose(file) != 0 && error.empty()) {
    error = "can't write the file";
  }
  if (!error.empty()) {
    std::error_code ec;
    std::filesystem::remove(path, ec);
    return false;
  }
  return true;
}

}  // namespace ui
}  // namespace xe
