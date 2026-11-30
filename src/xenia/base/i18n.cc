/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/base/i18n.h"

#include <mutex>
#include <unordered_map>

namespace xe {
namespace i18n {

namespace {

struct State {
  std::mutex mutex;
  Translator translator;
  // msgid -> translation; never erased, so returned pointers stay valid.
  std::unordered_map<std::string, std::string> cache;
  std::vector<uint32_t> codepoints;
  std::string language;
};

State& state() {
  static State* s = new State();
  return *s;
}

const std::string& Lookup(State& s, const std::string& msgid) {
  auto it = s.cache.find(msgid);
  if (it != s.cache.end()) {
    return it->second;
  }
  std::string translated;
  if (s.translator && !msgid.empty()) {
    translated = s.translator(msgid.c_str());
  }
  if (translated.empty()) {
    translated = msgid;
  }
  return s.cache.emplace(msgid, std::move(translated)).first->second;
}

}  // namespace

void SetTranslator(Translator translator) {
  State& s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  // Set once at startup; the cache isn't cleared, as pointers into it may
  // already be out.
  s.translator = std::move(translator);
}

const char* Translate(const char* msgid) {
  if (!msgid) {
    return "";
  }
  State& s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  return Lookup(s, msgid).c_str();
}

const std::string& Translate(const std::string& msgid) {
  State& s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  return Lookup(s, msgid);
}

void SetLanguageCodepoints(std::vector<uint32_t> codepoints,
                           std::string language) {
  State& s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  s.codepoints = std::move(codepoints);
  s.language = std::move(language);
}

const std::vector<uint32_t>& LanguageCodepoints() { return state().codepoints; }

const std::string& Language() { return state().language; }

}  // namespace i18n
}  // namespace xe
