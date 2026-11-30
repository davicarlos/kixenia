/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_BASE_I18N_H_
#define XENIA_BASE_I18N_H_

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Translation for code that can't use wxWidgets' _(): the in-game (ImGui)
// screens and anything the kernel shows. The interface installs the
// translator once it has loaded the catalog; until then, and for text the
// catalog lacks, the English text comes back.
//
// XE_TR("text") translates; XE_TR_NOOP("text") only marks text for the
// catalog, for tables translated later with XE_TR(variable).
namespace xe {
namespace i18n {

// Returns the UTF-8 translation of |msgid|, or an empty string for none.
using Translator = std::function<std::string(const char* msgid)>;

void SetTranslator(Translator translator);

// The translation of |msgid|, valid for the life of the program.
const char* Translate(const char* msgid);
const std::string& Translate(const std::string& msgid);

// The characters the active language's text uses beyond Latin, Greek and
// Cyrillic, for the in-game font to load. Set with the translator.
void SetLanguageCodepoints(std::vector<uint32_t> codepoints,
                           std::string language);
const std::vector<uint32_t>& LanguageCodepoints();
// The active language as an ISO code ("ja", "zh_CN"), empty for English.
const std::string& Language();

}  // namespace i18n
}  // namespace xe

#define XE_TR(text) ::xe::i18n::Translate(text)
#define XE_TR_NOOP(text) text

#endif  // XENIA_BASE_I18N_H_
