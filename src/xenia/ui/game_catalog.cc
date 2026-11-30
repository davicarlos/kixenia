/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/game_catalog.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string_view>
#include <system_error>

#include "third_party/fmt/include/fmt/format.h"
#include "xenia/base/logging.h"
#include "xenia/ui/game_details.h"
#include "xenia/ui/http_fetch.h"
#include "xenia/ui/wx_locale.h"

#include <wx/translation.h>

namespace xe {
namespace ui {

namespace {

// How long a title is left alone after the catalog couldn't be reached (it
// times out now and then under a burst of lookups).
constexpr auto kFailRetry = std::chrono::hours(1);

// The marketplace's category ids, all under 3000 ("Game Genres"): the game
// genres are 3001 to 3024; 3025 is "Xbox LIVE Marketplace", 3027 "Xbox LIVE
// Games", 3028 "Kinect", and the 33xx ones are video kinds ("TV Shows",
// "Music Videos"...) and "Xbox 360 Exclusives".
constexpr int kGenreRoot = 3000;
constexpr int kLastGenre = 3024;
constexpr int kKinectCategory = 3028;

// The marketplace's locale for the interface language: its genre names and
// descriptions come translated by the marketplace itself. Languages it has
// no store for get English.
const std::string& MarketplaceLocale() {
  static const std::string locale = []() -> std::string {
    static const std::pair<const char*, const char*> kLocales[] = {
        {"pt_BR", "pt-BR"}, {"pt", "pt-PT"}, {"zh_TW", "zh-TW"},
        {"zh_CN", "zh-CN"}, {"zh", "zh-CN"}, {"de", "de-DE"},
        {"fr", "fr-FR"},    {"es", "es-ES"}, {"it", "it-IT"},
        {"ja", "ja-JP"},    {"ko", "ko-KR"}, {"ru", "ru-RU"},
        {"pl", "pl-PL"},    {"nl", "nl-NL"}, {"sv", "sv-SE"},
        {"da", "da-DK"},    {"fi", "fi-FI"}, {"cs", "cs-CZ"},
        {"hu", "hu-HU"},    {"sk", "sk-SK"}, {"tr", "tr-TR"},
        {"el", "el-GR"},
    };
    const std::string language = GetActiveLocaleCanonicalName();
    for (const auto& [code, locale] : kLocales) {
      if (language == code ||
          language.rfind(std::string(code) + "_", 0) == 0) {
        return locale;
      }
    }
    return "en-US";
  }();
  return locale;
}

std::filesystem::path CachePath(const std::filesystem::path& dir,
                                uint32_t title_id) {
  // -3: one file per marketplace locale (-2 was always pt-BR; -1 kept the
  // non-genre categories as genres).
  return dir / fmt::format("{:08X}-{}-3.txt", title_id, MarketplaceLocale());
}

std::filesystem::path FailMarker(const std::filesystem::path& dir,
                                 uint32_t title_id) {
  return dir / fmt::format("{:08X}.fail", title_id);
}

// Licensed titles carry their publisher's two letters in the top half of the
// id ("MS" 4D53, "AV" 4156, "CC" 4343...); homebrew rarely does.
bool LicensedTitleId(uint32_t title_id) {
  const char a = char(title_id >> 24);
  const char b = char((title_id >> 16) & 0xFF);
  return a >= 'A' && a <= 'Z' && b >= 'A' && b <= 'Z';
}

std::string DecodeEntities(std::string_view in) {
  std::string out;
  out.reserve(in.size());
  for (size_t i = 0; i < in.size(); ++i) {
    if (in[i] != '&') {
      out += in[i];
      continue;
    }
    const size_t end = in.find(';', i);
    if (end == std::string_view::npos || end - i > 10) {
      out += in[i];
      continue;
    }
    const std::string_view name = in.substr(i + 1, end - i - 1);
    uint32_t code = 0;
    if (name == "amp") {
      code = '&';
    } else if (name == "lt") {
      code = '<';
    } else if (name == "gt") {
      code = '>';
    } else if (name == "quot") {
      code = '"';
    } else if (name == "apos") {
      code = '\'';
    } else if (name.size() > 1 && name[0] == '#') {
      const bool hex = name[1] == 'x' || name[1] == 'X';
      code = uint32_t(std::strtoul(
          std::string(name.substr(hex ? 2 : 1)).c_str(), nullptr,
          hex ? 16 : 10));
    }
    if (!code) {
      out += in[i];
      continue;
    }
    // UTF-8.
    if (code < 0x80) {
      out += char(code);
    } else if (code < 0x800) {
      out += char(0xC0 | (code >> 6));
      out += char(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
      out += char(0xE0 | (code >> 12));
      out += char(0x80 | ((code >> 6) & 0x3F));
      out += char(0x80 | (code & 0x3F));
    } else {
      out += char(0xF0 | (code >> 18));
      out += char(0x80 | ((code >> 12) & 0x3F));
      out += char(0x80 | ((code >> 6) & 0x3F));
      out += char(0x80 | (code & 0x3F));
    }
    i = end;
  }
  return out;
}

// The text of the first <live:|tag|> at or after |from|, entities decoded.
std::string TagText(std::string_view xml, std::string_view tag,
                    size_t from = 0) {
  const std::string open = fmt::format("<live:{}>", tag);
  const size_t start = xml.find(open, from);
  if (start == std::string_view::npos) {
    return {};
  }
  const size_t begin = start + open.size();
  const size_t end = xml.find('<', begin);
  if (end == std::string_view::npos) {
    return {};
  }
  return DecodeEntities(xml.substr(begin, end - begin));
}

std::string Trim(std::string s) {
  const auto space = [](unsigned char c) { return std::isspace(c) != 0; };
  while (!s.empty() && space(s.back())) {
    s.pop_back();
  }
  size_t lead = 0;
  while (lead < s.size() && space(s[lead])) {
    ++lead;
  }
  return s.substr(lead);
}

// "(Online Interactions Not Rated by the ESRB)" opens many descriptions.
std::string CleanDescription(std::string text) {
  text = Trim(std::move(text));
  if (!text.empty() && text.front() == '(') {
    const size_t close = text.find(')');
    if (close != std::string::npos && close < 80 &&
        text.find("ESRB") < close) {
      text = Trim(text.substr(close + 1));
    }
  }
  return text;
}

struct Parsed {
  bool found = false;
  CatalogInfo info;
};

Parsed ParseCatalog(std::string_view xml) {
  Parsed parsed;
  // A title the catalog doesn't know still comes back as an entry, with no
  // title and no categories.
  if (TagText(xml, "fullTitle").empty()) {
    return parsed;
  }
  parsed.found = true;
  CatalogInfo& info = parsed.info;
  constexpr std::string_view kCategory = "<live:category>";
  for (size_t pos = xml.find(kCategory); pos != std::string_view::npos;
       pos = xml.find(kCategory, pos + kCategory.size())) {
    const size_t end = xml.find("</live:category>", pos);
    if (end == std::string_view::npos) {
      break;
    }
    const std::string_view entry = xml.substr(pos, end - pos);
    const int id = std::atoi(TagText(entry, "categoryId").c_str());
    const int system = std::atoi(TagText(entry, "system").c_str());
    const std::string name = Trim(TagText(entry, "name"));
    if (id == kKinectCategory) {
      info.kinect = true;
    } else if (system == kGenreRoot && id > kGenreRoot && id <= kLastGenre &&
               !name.empty() &&
               std::find(info.genres.begin(), info.genres.end(), name) ==
                   info.genres.end()) {
      info.genres.push_back(name);
    }
  }
  info.developer = Trim(TagText(xml, "developer"));
  info.publisher = Trim(TagText(xml, "publisher"));
  const std::string date = TagText(xml, "releaseDate");
  if (date.size() >= 4 && date.compare(0, 4, "2000") > 0) {
    info.year = date.substr(0, 4);
  }
  info.players_local =
      std::atoi(TagText(xml, "offlinePlayersMax").c_str());
  info.players_online =
      std::atoi(TagText(xml, "onlineMultiplayerMax").c_str());
  info.description = CleanDescription(TagText(xml, "description"));
  if (info.description.empty()) {
    info.description = CleanDescription(TagText(xml, "reducedDescription"));
  }
  return parsed;
}

std::string Escape(const std::string& value) {
  std::string out;
  for (char c : value) {
    if (c == '\\') {
      out += "\\\\";
    } else if (c == '\n') {
      out += "\\n";
    } else if (c == '\r') {
    } else if (c == '\t') {
      out += ' ';
    } else {
      out += c;
    }
  }
  return out;
}

std::string Unescape(const std::string& value) {
  std::string out;
  for (size_t i = 0; i < value.size(); ++i) {
    if (value[i] == '\\' && i + 1 < value.size()) {
      ++i;
      out += value[i] == 'n' ? '\n' : value[i];
    } else {
      out += value[i];
    }
  }
  return out;
}

bool WriteCache(const std::filesystem::path& path, const Parsed& parsed) {
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  auto temp = path;
  temp += ".part";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) {
      return false;
    }
    const CatalogInfo& info = parsed.info;
    out << "found\t" << (parsed.found ? 1 : 0) << '\n';
    for (const auto& genre : info.genres) {
      out << "genre\t" << Escape(genre) << '\n';
    }
    out << "kinect\t" << (info.kinect ? 1 : 0) << '\n';
    out << "developer\t" << Escape(info.developer) << '\n';
    out << "publisher\t" << Escape(info.publisher) << '\n';
    out << "year\t" << Escape(info.year) << '\n';
    out << "players_local\t" << info.players_local << '\n';
    out << "players_online\t" << info.players_online << '\n';
    out << "description\t" << Escape(info.description) << '\n';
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

std::optional<CatalogInfo> LoadCatalogInfo(
    const std::filesystem::path& cache_dir, uint32_t title_id) {
  if (cache_dir.empty()) {
    return std::nullopt;
  }
  std::ifstream in(CachePath(cache_dir, title_id), std::ios::binary);
  if (!in) {
    return std::nullopt;
  }
  CatalogInfo info;
  bool found = false;
  std::string line;
  while (std::getline(in, line)) {
    const size_t tab = line.find('\t');
    if (tab == std::string::npos) {
      continue;
    }
    const std::string key = line.substr(0, tab);
    const std::string value = Unescape(line.substr(tab + 1));
    if (key == "found") {
      found = value == "1";
    } else if (key == "genre") {
      info.genres.push_back(value);
    } else if (key == "kinect") {
      info.kinect = value == "1";
    } else if (key == "developer") {
      info.developer = value;
    } else if (key == "publisher") {
      info.publisher = value;
    } else if (key == "year") {
      info.year = value;
    } else if (key == "players") {
      // Written as words by earlier versions, in Portuguese: "1–4 (até 8
      // online)". The numbers are what's kept.
      int local = 0, online = 0;
      if (std::sscanf(value.c_str(), "1–%d", &local) != 1 &&
          value.rfind("1", 0) == 0) {
        local = 1;
      }
      const size_t upto = value.find("até ");
      if (upto != std::string::npos) {
        online = std::atoi(value.c_str() + upto + 4);
      }
      info.players_local = local;
      info.players_online = online;
    } else if (key == "players_local") {
      info.players_local = std::atoi(value.c_str());
    } else if (key == "players_online") {
      info.players_online = std::atoi(value.c_str());
    } else if (key == "description") {
      info.description = value;
    }
  }
  if (info.kinect) {
    info.genres.push_back("Kinect");
  }
  if (!found && !LicensedTitleId(title_id)) {
    info.genres.push_back("Homebrew");
  }
  // "Outros" says nothing next to a real tag.
  if (info.genres.size() > 1) {
    info.genres.erase(std::remove_if(info.genres.begin(), info.genres.end(),
                                     [](const std::string& g) {
                                       return g == "Outros" || g == "Other";
                                     }),
                      info.genres.end());
  }
  return info;
}

bool CatalogInfoWanted(const std::filesystem::path& cache_dir,
                       uint32_t title_id) {
  if (cache_dir.empty() || title_id == 0 || title_id == 0xFFFFFFFF) {
    return false;
  }
  std::error_code ec;
  if (std::filesystem::is_regular_file(CachePath(cache_dir, title_id), ec)) {
    return false;
  }
  const auto when =
      std::filesystem::last_write_time(FailMarker(cache_dir, title_id), ec);
  return ec || std::filesystem::file_time_type::clock::now() - when >=
                   kFailRetry;
}

bool FetchCatalogInfo(const std::filesystem::path& cache_dir,
                      uint32_t title_id, const std::atomic<bool>* cancel) {
  const auto url_for = [title_id](const std::string& locale) {
    return fmt::format(
        "http://catalog.xboxlive.com/Catalog/Catalog.asmx/Query?"
        "methodName=FindGames&Names=Locale&Values={0}&Names=LegalLocale&"
        "Values={0}&Names=Store&Values=1&Names=PageSize&Values=10&"
        "Names=PageNum&Values=1&Names=DetailView&Values=5&"
        "Names=OfferFilterLevel&Values=1&Names=MediaIds&"
        "Values=66acd000-77fe-1000-9115-d802{1:08x}&Names=UserTypes&Values=2&"
        "Names=MediaTypes&Values=1&Names=MediaTypes&Values=21&"
        "Names=MediaTypes&Values=23&Names=MediaTypes&Values=37&"
        "Names=MediaTypes&Values=46",
        locale, title_id);
  };
  std::string url = url_for(MarketplaceLocale());
  HttpResponse response;
  const auto fail = [&]() {
    std::error_code ec;
    std::filesystem::create_directories(cache_dir, ec);
    std::ofstream(FailMarker(cache_dir, title_id), std::ios::trunc);
    std::filesystem::last_write_time(
        FailMarker(cache_dir, title_id),
        std::filesystem::file_time_type::clock::now(), ec);
    return false;
  };
  if (!HttpGet(url, response, 2 * 1024 * 1024, cancel)) {
    XELOGW("Dashboard: catalog lookup for {:08X} failed: {}", title_id,
           response.error);
    return fail();
  }
  const std::string_view xml(
      reinterpret_cast<const char*>(response.body.data()),
      response.body.size());
  if (xml.find("<feed") == std::string_view::npos) {
    XELOGW("Dashboard: catalog answer for {:08X} is not a feed", title_id);
    return fail();
  }
  Parsed parsed = ParseCatalog(xml);
  // A title its market doesn't sell is listed in the American one.
  if (!parsed.found && MarketplaceLocale() != "en-US") {
    HttpResponse english;
    if (HttpGet(url_for("en-US"), english, 2 * 1024 * 1024, cancel)) {
      const std::string_view english_xml(
          reinterpret_cast<const char*>(english.body.data()),
          english.body.size());
      if (english_xml.find("<feed") != std::string_view::npos) {
        Parsed fallback = ParseCatalog(english_xml);
        if (fallback.found) {
          parsed = std::move(fallback);
        }
      }
    }
  }
  if (!WriteCache(CachePath(cache_dir, title_id), parsed)) {
    XELOGW("Dashboard: could not save the catalog entry of {:08X}", title_id);
    return false;
  }
  std::error_code ec;
  std::filesystem::remove(FailMarker(cache_dir, title_id), ec);
  XELOGI("Dashboard: catalog entry for {:08X}: {}", title_id,
         parsed.found ? JoinGenres(parsed.info.genres) : "not listed");
  return true;
}

// "1–4 (up to 8 online)", in the interface's language.
static std::string PlayersText(const CatalogInfo& info) {
  wxString text;
  if (info.players_local > 1) {
    text = wxString::FromUTF8("1–") << info.players_local;
  } else if (info.players_local == 1) {
    text = "1";
  }
  if (info.players_online > 1) {
    const wxString online =
        wxString::Format(_("up to %d online"), info.players_online);
    text = text.empty() ? online : text + " (" + online + ")";
  }
  return text.utf8_string();
}

void MergeCatalogInfo(GameDetails& details, const CatalogInfo& info) {
  auto fill = [](std::string& field, const std::string& value) {
    if (field.empty()) {
      field = value;
    }
  };
  fill(details.genre, JoinGenres(info.genres));
  if (info.kinect) {
    fill(details.kinect, wxString(_("Yes")).utf8_string());
  }
  fill(details.developer, info.developer);
  fill(details.publisher, info.publisher);
  fill(details.year, info.year);
  fill(details.players, PlayersText(info));
  fill(details.description, info.description);
}

std::string ShortGenre(const std::string& genre) {
  // The marketplace's long names, in Portuguese and English.
  static const std::pair<const char*, const char*> kShort[] = {
      {"Quebra-cabeça e Conhecimentos Gerais", "Quebra-cabeça"},
      {"Esportes e Recreação", "Esportes"},
      {"Corrida e Vôo", "Corrida"},
      {"Jogo de Plataforma", "Plataforma"},
      {"Estratégia e Simulação", "Estratégia"},
      {"Cartas e Tabuleiro", "Tabuleiro"},
      {"Puzzle & Trivia", "Puzzle"},
      {"Sports & Recreation", "Sports"},
      {"Racing & Flying", "Racing"},
      {"Strategy & Simulation", "Strategy"},
      {"Card & Board", "Board"},
  };
  for (const auto& [full, brief] : kShort) {
    if (genre == full) {
      return brief;
    }
  }
  return genre;
}

std::string ShortGenres(const std::string& joined) {
  constexpr std::string_view kSeparator = " \xc2\xb7 ";
  std::string out;
  size_t start = 0;
  while (true) {
    const size_t end = joined.find(kSeparator, start);
    if (!out.empty()) {
      out += kSeparator;
    }
    out += ShortGenre(joined.substr(start, end == std::string::npos
                                               ? std::string::npos
                                               : end - start));
    if (end == std::string::npos) {
      break;
    }
    start = end + kSeparator.size();
  }
  return out;
}

std::string JoinGenres(const std::vector<std::string>& genres) {
  std::string out;
  for (const auto& genre : genres) {
    if (!out.empty()) {
      out += " \xc2\xb7 ";
    }
    out += genre;
  }
  return out;
}

}  // namespace ui
}  // namespace xe
