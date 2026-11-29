/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/http_fetch.h"

#include "xenia/base/platform_win.h"

#include <winhttp.h>

#include "xenia/base/string.h"

namespace xe {
namespace ui {

namespace {

struct Handle {
  HINTERNET h = nullptr;
  ~Handle() {
    if (h) {
      WinHttpCloseHandle(h);
    }
  }
};

std::string LastError(const char* what) {
  return std::string(what) + " failed (" + std::to_string(GetLastError()) +
         ")";
}

}  // namespace

bool HttpGet(const std::string& url, HttpResponse& response, size_t max_bytes,
             const std::atomic<bool>* cancel) {
  response = {};
  const std::u16string wide_url = xe::to_utf16(url);
  const auto* url_w = reinterpret_cast<const wchar_t*>(wide_url.c_str());

  URL_COMPONENTS parts = {};
  parts.dwStructSize = sizeof(parts);
  wchar_t host[256] = {};
  wchar_t path[2048] = {};
  parts.lpszHostName = host;
  parts.dwHostNameLength = DWORD(std::size(host));
  parts.lpszUrlPath = path;
  parts.dwUrlPathLength = DWORD(std::size(path));
  wchar_t extra[2048] = {};
  parts.lpszExtraInfo = extra;
  parts.dwExtraInfoLength = DWORD(std::size(extra));
  if (!WinHttpCrackUrl(url_w, 0, 0, &parts)) {
    response.error = LastError("WinHttpCrackUrl");
    return false;
  }
  std::wstring object = std::wstring(path) + extra;
  const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;

  Handle session{WinHttpOpen(L"Kixenia", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                             WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS,
                             0)};
  if (!session.h) {
    response.error = LastError("WinHttpOpen");
    return false;
  }
  WinHttpSetTimeouts(session.h, 10000, 10000, 20000, 20000);
  Handle connection{WinHttpConnect(session.h, host, parts.nPort, 0)};
  if (!connection.h) {
    response.error = LastError("WinHttpConnect");
    return false;
  }
  Handle request{WinHttpOpenRequest(connection.h, L"GET", object.c_str(),
                                    nullptr, WINHTTP_NO_REFERER,
                                    WINHTTP_DEFAULT_ACCEPT_TYPES,
                                    secure ? WINHTTP_FLAG_SECURE : 0)};
  if (!request.h) {
    response.error = LastError("WinHttpOpenRequest");
    return false;
  }
  // Redirects are followed by default, HTTP to HTTPS included.
  if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                          WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(request.h, nullptr)) {
    response.error = LastError("WinHttpSendRequest");
    return false;
  }
  DWORD status = 0;
  DWORD status_size = sizeof(status);
  WinHttpQueryHeaders(request.h,
                      WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                      WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                      WINHTTP_NO_HEADER_INDEX);
  response.status = int(status);

  for (;;) {
    if (cancel && cancel->load()) {
      response.error = "cancelled";
      return false;
    }
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(request.h, &available)) {
      response.error = LastError("WinHttpQueryDataAvailable");
      return false;
    }
    if (!available) {
      break;
    }
    if (response.body.size() + available > max_bytes) {
      response.error = "response too large";
      return false;
    }
    const size_t offset = response.body.size();
    response.body.resize(offset + available);
    DWORD read = 0;
    if (!WinHttpReadData(request.h, response.body.data() + offset, available,
                         &read)) {
      response.error = LastError("WinHttpReadData");
      return false;
    }
    response.body.resize(offset + read);
  }
  if (status < 200 || status >= 300) {
    response.error = "HTTP " + std::to_string(status);
  }
  return response.error.empty();
}

}  // namespace ui
}  // namespace xe
