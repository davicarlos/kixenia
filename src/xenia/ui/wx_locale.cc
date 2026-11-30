/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 ******************************************************************************
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/wx_locale.h"

#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>

#include <wx/arrstr.h>
#include <wx/buffer.h>
#include <wx/intl.h>
#include <wx/string.h>
#include <wx/translation.h>

#include "xenia/base/cvar.h"
#include "xenia/base/embedded_bundle.h"
#include "xenia/base/i18n.h"
#include "xenia/base/logging.h"

#include "embedded_bundle_locale.h"

DEFINE_string(ui_locale, "",
              "UI locale as an ISO code (e.g. \"en\", \"de\", \"ja\"). "
              "Empty selects the system default.",
              "UI");

namespace xe {
namespace ui {

namespace {

// Decompresses the embedded locale bundle once and serves wxTranslations
// from it, replacing the on-disk wxFileTranslationsLoader. Entry names in
// the bundle are "<lang>/<domain>.mo" so a (domain, lang) lookup is a
// straight hash-map hit.
class EmbeddedTranslationsLoader final : public wxTranslationsLoader {
 public:
  EmbeddedTranslationsLoader()
      : bundle_(embedded_bundle_locale::kBundleData,
                embedded_bundle_locale::kBundleSize) {
    if (!bundle_.ok()) {
      return;
    }
    bundle_.ForEach([this](std::string_view name, std::string_view data) {
      auto slash = name.find('/');
      if (slash == std::string_view::npos) {
        return;
      }
      std::string lang(name.substr(0, slash));
      std::string_view rest = name.substr(slash + 1);
      const std::string_view kSuffix = ".mo";
      if (rest.size() <= kSuffix.size() ||
          rest.compare(rest.size() - kSuffix.size(), kSuffix.size(), kSuffix) !=
              0) {
        return;
      }
      std::string domain(rest.substr(0, rest.size() - kSuffix.size()));
      catalogs_[Key(domain, lang)] = data;
      languages_[domain].push_back(lang);
    });
  }

  wxMsgCatalog* LoadCatalog(const wxString& domain,
                            const wxString& lang) override {
    const std::string_view data =
        Find(domain.utf8_string(), lang.utf8_string(), nullptr);
    if (data.empty()) {
      return nullptr;
    }
    auto buf = wxScopedCharBuffer::CreateNonOwned(data.data(), data.size());
    return wxMsgCatalog::CreateFromData(buf, domain);
  }

  // The .mo of |lang|, or of its bare ISO code: wx hands lang as "de_DE"
  // while entries are keyed "de". |matched| gets the key that hit.
  std::string_view Find(const std::string& domain, const std::string& lang,
                        std::string* matched) const {
    auto it = catalogs_.find(Key(domain, lang));
    std::string hit = lang;
    if (it == catalogs_.end()) {
      auto underscore = lang.find('_');
      if (underscore != std::string::npos) {
        hit = lang.substr(0, underscore);
        it = catalogs_.find(Key(domain, hit));
      }
    }
    if (it == catalogs_.end()) {
      return {};
    }
    if (matched) {
      *matched = hit;
    }
    return it->second;
  }

  wxArrayString GetAvailableTranslations(
      const wxString& domain) const override {
    wxArrayString out;
    auto it = languages_.find(domain.utf8_string());
    if (it != languages_.end()) {
      for (const auto& lang : it->second) {
        out.Add(wxString::FromUTF8(lang));
      }
    }
    return out;
  }

 private:
  static std::string Key(const std::string& domain, const std::string& lang) {
    return lang + "\x1f" + domain;
  }

  EmbeddedBundle bundle_;
  std::unordered_map<std::string, std::string_view> catalogs_;
  std::unordered_map<std::string, std::vector<std::string>> languages_;
};

std::unique_ptr<wxLocale> g_locale;

// Every character the translations of a .mo use beyond U+024F (Latin), for
// the in-game font. GNU .mo: magic, revision, count, originals, translations.
std::vector<uint32_t> MoCodepoints(std::string_view mo) {
  std::set<uint32_t> found;
  auto word = [&](size_t offset) -> uint32_t {
    if (offset + 4 > mo.size()) {
      return 0;
    }
    uint32_t v;
    std::memcpy(&v, mo.data() + offset, 4);
    return v;
  };
  if (word(0) != 0x950412DEu) {
    return {};
  }
  const uint32_t count = word(8);
  const uint32_t table = word(16);
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t length = word(table + i * 8);
    const uint32_t offset = word(table + i * 8 + 4);
    if (size_t(offset) + length > mo.size()) {
      continue;
    }
    const auto* p = reinterpret_cast<const uint8_t*>(mo.data() + offset);
    const auto* end = p + length;
    while (p < end) {
      uint32_t c = *p++;
      int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
      c &= extra == 3 ? 0x07 : extra == 2 ? 0x0F : extra == 1 ? 0x1F : 0x7F;
      for (; extra > 0 && p < end; --extra) {
        c = c << 6 | (*p++ & 0x3F);
      }
      if (c > 0x24F) {
        found.insert(c);
      }
    }
  }
  return {found.begin(), found.end()};
}

// Scripts the in-game (ImGui) text can't draw: right to left, or letters
// that join and reorder (no shaping there). The in-game screens stay in
// English for them; the rest of the interface (GTK) is translated.
bool InGameTextUnsupported(const std::string& language) {
  static const char* const kUnsupported[] = {"ar", "fa", "ur", "hi", "bn",
                                             "ta"};
  for (const char* code : kUnsupported) {
    if (language == code || language.rfind(std::string(code) + "_", 0) == 0) {
      return true;
    }
  }
  return false;
}

}  // namespace

void InitializeWxLocale() {
  int lang_id = wxLANGUAGE_DEFAULT;
  if (!cvars::ui_locale.empty()) {
    const wxLanguageInfo* info =
        wxLocale::FindLanguageInfo(wxString::FromUTF8(cvars::ui_locale));
    if (info) {
      lang_id = info->Language;
    } else {
      XELOGW("Unknown ui_locale \"{}\"; falling back to system default.",
             cvars::ui_locale);
    }
  }

  g_locale = std::make_unique<wxLocale>();
  if (!g_locale->Init(lang_id, wxLOCALE_DONT_LOAD_DEFAULT)) {
    // The system lacks that locale (dates and numbers stay as they were);
    // the translations below don't depend on it.
    XELOGW("wxLocale::Init failed for language id {}.", lang_id);
  }

  // Translations of their own rather than wxLocale's, which it drops when
  // the system doesn't have the locale, from the embedded bundle.
  auto* trans = new wxTranslations();
  wxTranslations::Set(trans);
  if (lang_id != wxLANGUAGE_DEFAULT) {
    trans->SetLanguage(static_cast<wxLanguage>(lang_id));
  }
  auto* loader = new EmbeddedTranslationsLoader();
  trans->SetLoader(loader);
  if (!trans->AddCatalog("xenia", wxLANGUAGE_ENGLISH_US)) {
    XELOGI("No xenia translation catalog found for {}.",
           g_locale->GetCanonicalName().ToStdString(wxConvUTF8));
  }

  // The same catalog for the in-game screens.
  std::string language;
  const std::string best =
      trans->GetBestTranslation("xenia", wxLANGUAGE_ENGLISH_US).utf8_string();
  const std::string_view mo = loader->Find("xenia", best, &language);
  if (mo.empty() || language.empty() || language.rfind("en", 0) == 0) {
    return;
  }
  if (InGameTextUnsupported(language)) {
    XELOGI("In-game screens stay in English: they can't draw {} text.",
           language);
    return;
  }
  xe::i18n::SetLanguageCodepoints(MoCodepoints(mo), language);
  xe::i18n::SetTranslator([](const char* msgid) -> std::string {
    const wxString& text = wxGetTranslation(wxString::FromUTF8(msgid));
    return text.utf8_string();
  });
  XELOGI("Interface language: {}", language);
}

std::string GetActiveLocaleCanonicalName() {
  // The language shown, which may differ from the system locale's.
  if (auto* trans = wxTranslations::Get()) {
    const wxString best =
        trans->GetBestTranslation("xenia", wxLANGUAGE_ENGLISH_US);
    if (!best.empty()) {
      return best.utf8_string();
    }
  }
  if (!g_locale) {
    return {};
  }
  return g_locale->GetCanonicalName().ToStdString(wxConvUTF8);
}

}  // namespace ui
}  // namespace xe
