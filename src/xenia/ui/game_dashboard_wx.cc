/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/game_dashboard_wx.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <unordered_map>

#include <wx/datetime.h>
#include <wx/dcbuffer.h>
#include <wx/dcmemory.h>
#include <wx/graphics.h>
#include <wx/menu.h>
#include <wx/mstream.h>
#include <wx/settings.h>

#include "third_party/stb/stb_image.h"
#include "xenia/base/filesystem.h"
#include "xenia/kernel/util/game_avatar_awards.h"
#include "xenia/ui/console_avatar_wx.h"
#include "embedded_app_icon.h"
#include "xenia/ui/cover_download.h"
#include "xenia/ui/game_catalog.h"
#include "xenia/ui/icon_decode.h"

namespace xe {
namespace ui {

namespace {

constexpr double kPi = 3.14159265358979323846;
// Box art is roughly 0.71 wide per unit of height.
constexpr double kCoverAspect = 0.71;
// Covers are kept at this height and scaled when drawn.
constexpr int kCoverWorkHeight = 640;
// How many cards to each side are drawn.
constexpr int kSideCards = 5;

const wxColour kBgTop(14, 22, 38);
const wxColour kBgBottom(6, 8, 14);
const wxColour kText(236, 240, 248);
const wxColour kTextDim(150, 162, 184);

double Smooth(double t) {
  t = std::clamp(t, 0.0, 1.0);
  return t * t * (3 - 2 * t);
}

double Lerp(double a, double b, double t) { return a + (b - a) * t; }

// A stable hue per title, so each card back has its own accent.
wxColour AccentFor(uint32_t title_id) {
  const double hue = double((title_id * 2654435761u) >> 8 & 0xFFFF) / 65536.0;
  const auto rgb = wxImage::HSVtoRGB(wxImage::HSVValue(hue, 0.55, 0.95));
  return wxColour(rgb.red, rgb.green, rgb.blue);
}

wxColour WithAlpha(const wxColour& c, int alpha) {
  return wxColour(c.Red(), c.Green(), c.Blue(), alpha);
}

// Decodes JPEG or PNG through stb_image: this build's wx has no JPEG handler.
wxImage DecodeImageFile(const std::filesystem::path& path) {
  const auto bytes = xe::filesystem::ReadAllBytes(path);
  if (bytes.empty()) {
    return wxImage();
  }
  int w = 0, h = 0, n = 0;
  unsigned char* pixels = stbi_load_from_memory(
      bytes.data(), int(bytes.size()), &w, &h, &n, STBI_rgb_alpha);
  if (!pixels) {
    return wxImage();
  }
  wxImage image(w, h, false);
  image.SetAlpha();
  unsigned char* rgb = image.GetData();
  unsigned char* alpha = image.GetAlpha();
  const size_t count = size_t(w) * h;
  for (size_t i = 0; i < count; ++i) {
    rgb[i * 3 + 0] = pixels[i * 4 + 0];
    rgb[i * 3 + 1] = pixels[i * 4 + 1];
    rgb[i * 3 + 2] = pixels[i * 4 + 2];
    alpha[i] = pixels[i * 4 + 3];
  }
  stbi_image_free(pixels);
  return image;
}

// The bottom of a cover mirrored and faded out, drawn under the card as its
// reflection on the floor. Baked once because a graphics context cannot draw
// a bitmap with a gradient of opacity.
wxImage MakeReflection(const wxImage& cover) {
  if (!cover.IsOk()) {
    return wxImage();
  }
  const int w = cover.GetWidth();
  const int h = std::max(1, int(cover.GetHeight() * 0.22));
  wxImage mirrored = cover.Mirror(false).GetSubImage(wxRect(0, 0, w, h));
  if (!mirrored.HasAlpha()) {
    mirrored.InitAlpha();
  }
  unsigned char* alpha = mirrored.GetAlpha();
  for (int y = 0; y < h; ++y) {
    const double fade = 0.32 * (1.0 - double(y) / h) * (1.0 - double(y) / h);
    for (int x = 0; x < w; ++x) {
      unsigned char& a = alpha[size_t(y) * w + x];
      a = static_cast<unsigned char>(a * fade);
    }
  }
  return mirrored;
}

// Pixels handed from the worker to the UI thread. A wxImage can't cross
// threads: its reference count isn't atomic.
struct ImageData {
  int width = 0, height = 0;
  std::vector<unsigned char> rgb, alpha;

  static ImageData From(const wxImage& image) {
    ImageData data;
    if (!image.IsOk()) {
      return data;
    }
    data.width = image.GetWidth();
    data.height = image.GetHeight();
    const size_t count = size_t(data.width) * data.height;
    data.rgb.assign(image.GetData(), image.GetData() + count * 3);
    if (image.HasAlpha()) {
      data.alpha.assign(image.GetAlpha(), image.GetAlpha() + count);
    }
    return data;
  }
  wxImage ToImage() const {
    if (width <= 0 || height <= 0) {
      return wxImage();
    }
    wxImage image(width, height, false);
    std::memcpy(image.GetData(), rgb.data(), rgb.size());
    if (!alpha.empty()) {
      image.SetAlpha();
      std::memcpy(image.GetAlpha(), alpha.data(), alpha.size());
    }
    return image;
  }
};

// |image| scaled to cover |size|, cropping what is over.
wxImage CoverWindow(const wxImage& image, const wxSize& size) {
  if (!image.IsOk() || image.GetWidth() <= 0 || image.GetHeight() <= 0 ||
      size.x <= 0 || size.y <= 0) {
    return wxImage();
  }
  const double k = std::max(double(size.x) / image.GetWidth(),
                            double(size.y) / image.GetHeight());
  const int w = std::max(size.x, int(std::ceil(image.GetWidth() * k)));
  const int h = std::max(size.y, int(std::ceil(image.GetHeight() * k)));
  return image.Scale(w, h, wxIMAGE_QUALITY_HIGH)
      .GetSubImage(wxRect((w - size.x) / 2, (h - size.y) / 2, size.x, size.y));
}

// Breaks `text` into lines no wider than `width`, at most `max_lines`, the
// last one ellipsized when the text does not fit.
std::vector<wxString> WrapText(wxGraphicsContext* gc, const wxString& text,
                               double width, size_t max_lines) {
  std::vector<wxString> lines;
  if (max_lines == 0) {
    return lines;
  }
  auto measure = [gc](const wxString& s) {
    double w = 0, h = 0;
    gc->GetTextExtent(s, &w, &h);
    return w;
  };
  wxString normalized = text;
  normalized.Replace("\r", "");
  const wxArrayString paragraphs = wxSplit(normalized, '\n', '\0');
  bool truncated = false;
  for (size_t p = 0; p < paragraphs.size() && !truncated; ++p) {
    wxString line;
    for (const wxString& word : wxSplit(paragraphs[p], ' ', '\0')) {
      if (word.empty()) {
        continue;
      }
      const wxString candidate = line.empty() ? word : line + " " + word;
      if (line.empty() || measure(candidate) <= width) {
        line = candidate;
        continue;
      }
      lines.push_back(line);
      line = word;
      if (lines.size() >= max_lines) {
        truncated = true;
        break;
      }
    }
    if (truncated) {
      break;
    }
    if (!line.empty()) {
      lines.push_back(line);
      if (lines.size() >= max_lines && p + 1 < paragraphs.size()) {
        truncated = true;
      }
    }
  }
  if (lines.size() > max_lines) {
    lines.resize(max_lines);
    truncated = true;
  }
  // A single word wider than the line also needs cutting.
  if (!lines.empty() && measure(lines.back()) > width) {
    truncated = true;
  }
  if (truncated && !lines.empty()) {
    wxString& last = lines.back();
    const wxString ellipsis = wxString::FromUTF8("\xe2\x80\xa6");
    while (!last.empty() && measure(last + ellipsis) > width) {
      last.RemoveLast();
    }
    last += ellipsis;
  }
  return lines;
}

wxFont MakeFont(double pixel_height, bool bold, bool italic = false) {
  wxFont font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
  font.SetPixelSize(wxSize(0, std::max(6, int(pixel_height + 0.5))));
  font.SetWeight(bold ? wxFONTWEIGHT_BOLD : wxFONTWEIGHT_NORMAL);
  font.SetStyle(italic ? wxFONTSTYLE_ITALIC : wxFONTSTYLE_NORMAL);
  return font;
}

void FillRoundRect(wxGraphicsContext* gc, const wxRect2DDouble& r,
                   double radius, const wxColour& c) {
  gc->SetPen(*wxTRANSPARENT_PEN);
  gc->SetBrush(gc->CreateBrush(wxBrush(c)));
  gc->DrawRoundedRectangle(r.m_x, r.m_y, r.m_width, r.m_height, radius);
}

// How wide the key of a control hint is: a round button for a letter, a
// pill for the shoulder buttons ("LB RB", "LT RT"), as the avatar editor
// draws them.
double HintKeyWidth(wxGraphicsContext* gc, double size, const wxString& key) {
  if (key.length() <= 1) {
    return size;
  }
  gc->SetFont(MakeFont(size * 0.5, true), *wxWHITE);
  double tw = 0, th = 0;
  gc->GetTextExtent(key, &tw, &th);
  return std::max(size, tw + size * 0.8);
}

// A control hint: the key, then what it does.
double DrawButtonHint(wxGraphicsContext* gc, double x, double y, double size,
                      const wxString& glyph, const wxColour& colour,
                      const wxString& label) {
  const double key_w = HintKeyWidth(gc, size, glyph);
  gc->SetPen(*wxTRANSPARENT_PEN);
  gc->SetBrush(gc->CreateBrush(wxBrush(colour)));
  double tw = 0, th = 0;
  if (glyph.length() <= 1) {
    gc->DrawEllipse(x, y, size, size);
    gc->SetFont(MakeFont(size * 0.62, true), wxColour(16, 16, 20));
  } else {
    gc->DrawRoundedRectangle(x, y, key_w, size, size / 2);
    gc->SetFont(MakeFont(size * 0.5, true), *wxWHITE);
  }
  gc->GetTextExtent(glyph, &tw, &th);
  gc->DrawText(glyph, x + (key_w - tw) / 2, y + (size - th) / 2);
  gc->SetFont(MakeFont(size * 0.62, false), kText);
  gc->GetTextExtent(label, &tw, &th);
  gc->DrawText(label, x + key_w + size * 0.3, y + (size - th) / 2);
  return x + key_w + size * 0.3 + tw + size * 1.2;
}

// A whole-case scan (back, spine and front side by side, as XboxUnity has
// them) cut down to its front, the right-hand part as tall as the scan.
wxImage CoverFront(const wxImage& image) {
  const int w = image.GetWidth();
  const int h = image.GetHeight();
  if (w <= h * 1.2) {
    return image;
  }
  const int front = std::min(w, int(std::lround(h * kCoverAspect)));
  return image.GetSubImage(wxRect(w - front, 0, front, h));
}

}  // namespace

GameDashboard::JobThread::JobThread() {
  thread_ = std::thread([this]() {
    for (;;) {
      std::function<void()> job;
      {
        std::unique_lock lock(mutex_);
        cv_.wait(lock, [this]() { return stop_ || !jobs_.empty(); });
        if (stop_) {
          return;
        }
        job = std::move(jobs_.front());
        jobs_.pop_front();
      }
      job();
    }
  });
}

void GameDashboard::JobThread::Post(std::function<void()> job) {
  {
    std::lock_guard lock(mutex_);
    if (stop_) {
      return;
    }
    jobs_.push_back(std::move(job));
  }
  cv_.notify_one();
}

void GameDashboard::JobThread::Stop() {
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
    jobs_.clear();
  }
  cv_.notify_all();
  if (thread_.joinable()) {
    thread_.join();
  }
}

struct GameDashboard::DecodedCover {
  uint32_t title_id = 0;
  uint32_t version = 0;
  std::filesystem::path path;
  // Where downloaded art is kept, and whether to fetch it when missing.
  std::filesystem::path cover_cache;
  bool may_download = false;
  // Nothing was found locally and a download is worth a try.
  bool wants_download = false;
  // Where catalog answers are kept, and whether to ask for this title.
  std::filesystem::path catalog_cache;
  bool wants_catalog = false;
  GameDetails details;
  ImageData cover;
  ImageData reflection;
};

GameDashboard::GameDashboard(wxWindow* parent)
    : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
               wxWANTS_CHARS | wxFULL_REPAINT_ON_RESIZE),
      timer_(this) {
  SetBackgroundStyle(wxBG_STYLE_PAINT);
  last_tick_ = std::chrono::steady_clock::now();
  Bind(wxEVT_PAINT, &GameDashboard::OnPaint, this);
  Bind(wxEVT_TIMER, [this](wxTimerEvent&) { OnTimer(); });
  Bind(wxEVT_KEY_DOWN, &GameDashboard::OnKeyDown, this);
  for (auto type :
       {wxEVT_LEFT_DOWN, wxEVT_LEFT_DCLICK, wxEVT_RIGHT_UP, wxEVT_MOTION,
        wxEVT_MOUSEWHEEL, wxEVT_LEAVE_WINDOW}) {
    Bind(type, &GameDashboard::OnMouse, this);
  }
  Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
    resized_at_ = clock_;
    StartAnimation();
    Refresh(false);
    e.Skip();
  });
  empty_text_ =
      _("No games yet. Use File > Open or scan a folder to add some.");
  StartAnimation();
}

GameDashboard::~GameDashboard() {
  timer_.Stop();
  // Joined before the window goes: a job reports back through it.
  fetch_cancel_ = true;
  fetcher_.Stop();
  catalog_fetcher_.Stop();
  worker_.Stop();
}

void GameDashboard::RunInBackground(std::function<void()> job) {
  worker_.Post(std::move(job));
}

void GameDashboard::SetCoverDownloads(const std::filesystem::path& cache_dir,
                                      bool automatic,
                                      const std::filesystem::path& catalog_dir) {
  cover_cache_ = cache_dir;
  cover_auto_download_ = automatic && !cache_dir.empty();
  catalog_cache_ = catalog_dir;
}

void GameDashboard::FetchCatalog(uint32_t title_id) {
  if (catalog_cache_.empty() || !cover_auto_download_ ||
      !catalogs_fetching_.insert(title_id).second) {
    return;
  }
  catalog_fetcher_.Post([this, dir = catalog_cache_, title_id]() {
    const bool fetched = FetchCatalogInfo(dir, title_id, &fetch_cancel_);
    if (fetch_cancel_ || !fetched) {
      return;
    }
    CallAfter([this, title_id]() { OnCatalogFetched(title_id); });
  });
}

void GameDashboard::PrefetchCatalog(const std::vector<uint32_t>& title_ids) {
  for (const uint32_t title_id : title_ids) {
    if (CatalogInfoWanted(catalog_cache_, title_id)) {
      FetchCatalog(title_id);
    }
  }
}

void GameDashboard::SetCategories(std::vector<wxString> labels,
                                  int selected) {
  categories_ = std::move(labels);
  category_ = std::clamp(selected, 0, std::max(0, int(categories_.size()) - 1));
  Refresh(false);
}

void GameDashboard::OnCatalogFetched(uint32_t title_id) {
  catalogs_fetching_.erase(title_id);
  if (catalog_fetched_cb_) {
    catalog_fetched_cb_(title_id);
  }
  const auto info = LoadCatalogInfo(catalog_cache_, title_id);
  if (!info) {
    return;
  }
  for (auto& slot : slots_) {
    if (slot.item.title_id == title_id && slot.details_loaded) {
      MergeCatalogInfo(slot.details, *info);
    }
  }
  Refresh(false);
}

bool GameDashboard::CanDownloadCover(int index, bool* has_download) const {
  if (index < 0 || index >= int(slots_.size()) || cover_cache_.empty()) {
    return false;
  }
  const Slot& slot = slots_[index];
  if (!slot.details_loaded || !slot.details.cover_path.empty() ||
      !ui::CanDownloadCover(slot.item.title_id)) {
    return false;
  }
  if (has_download) {
    std::error_code ec;
    *has_download = std::filesystem::is_regular_file(
        DownloadedCoverPath(cover_cache_, slot.item.title_id), ec);
  }
  return true;
}

void GameDashboard::DownloadAnotherCover(int index) {
  bool has_download = false;
  if (!CanDownloadCover(index, &has_download)) {
    return;
  }
  const uint32_t title_id = slots_[index].item.title_id;
  int& choice = cover_choice_[title_id];
  // The first request for a title that has none fetches the best one.
  if (has_download) {
    ++choice;
  }
  FetchCover(title_id, choice);
}

void GameDashboard::FetchCover(uint32_t title_id, int choice) {
  if (cover_cache_.empty() || !covers_fetching_.insert(title_id).second) {
    return;
  }
  fetcher_.Post([this, dir = cover_cache_, title_id, choice]() {
    const CoverDownload result =
        DownloadCover(dir, title_id, choice, &fetch_cancel_);
    if (fetch_cancel_) {
      return;
    }
    CallAfter([this, title_id, result]() {
      OnCoverFetched(title_id, result == CoverDownload::kSaved);
    });
  });
}

void GameDashboard::OnCoverFetched(uint32_t title_id, bool saved) {
  covers_fetching_.erase(title_id);
  if (!saved) {
    return;
  }
  // Decoded again when near the selection; the old art stays up meanwhile.
  for (auto& slot : slots_) {
    if (slot.item.title_id == title_id) {
      slot.cover_loaded = false;
    }
  }
  StartAnimation();
}

void GameDashboard::SetEmptyText(const wxString& text) {
  if (text != empty_text_) {
    empty_text_ = text;
    Refresh(false);
  }
}

void GameDashboard::SetItems(std::vector<Item> items) {
  // Keep what was decoded for releases still listed: a sort or a search
  // reorders the same titles.
  std::unordered_map<uint64_t, Slot> old;
  for (auto& slot : slots_) {
    old.emplace(uint64_t(slot.item.title_id) << 32 | slot.item.version,
                std::move(slot));
  }
  slots_.clear();
  slots_.reserve(items.size());
  for (auto& item : items) {
    const uint64_t key = uint64_t(item.title_id) << 32 | item.version;
    Slot slot;
    auto it = old.find(key);
    if (it != old.end() && it->second.item.path == item.path) {
      slot = std::move(it->second);
      // The award icons follow the list: load them again when it changed
      // (an award earned since).
      const auto& was = slot.item.avatar_award_list;
      const auto& now = item.avatar_award_list;
      bool same = was.size() == now.size();
      for (size_t i = 0; same && i < now.size(); ++i) {
        same = was[i].asset_id == now[i].asset_id &&
               was[i].earned == now[i].earned;
      }
      if (!same) {
        slot.details_loaded = false;
        slot.award_icons.clear();
        slot.award_assets.clear();
      }
    }
    slot.item = std::move(item);
    slots_.push_back(std::move(slot));
  }
  selection_ = slots_.empty() ? -1 : 0;
  scroll_ = std::max(0, selection_);
  flip_ = flip_target_ = 0.0;
  SetHoverAward(-1);
  StartAnimation();
  Refresh(false);
}

void GameDashboard::SetSelection(int index, bool notify) {
  if (slots_.empty()) {
    selection_ = -1;
    return;
  }
  index = std::clamp(index, 0, int(slots_.size()) - 1);
  if (index != selection_) {
    selection_ = index;
    // A new card arrives face up.
    flip_ = flip_target_ = 0.0;
    SetHoverAward(-1);
    if (!notify) {
      scroll_ = index;
    }
  }
  StartAnimation();
  Refresh(false);
  if (notify && selection_changed_cb_) {
    selection_changed_cb_();
  }
}

void GameDashboard::MoveSelection(int delta) {
  if (slots_.empty()) {
    return;
  }
  SetSelection(selection_ < 0 ? 0 : selection_ + delta);
}

void GameDashboard::Navigate(int delta) {
  if (selection_ >= 0 && flip_target_ > 0.5) {
    const size_t count =
        std::min(slots_[selection_].item.avatar_award_list.size(),
                 award_rects_.empty() ? size_t(0) : award_rects_.size());
    if (count) {
      const int last = int(count) - 1;
      SetHoverAward(hover_award_ < 0
                        ? (delta > 0 ? 0 : last)
                        : std::clamp(hover_award_ + delta, 0, last));
      // Bring it into view when the back is scrolled away from it.
      const auto& box = award_rects_[hover_award_];
      const double top = back_view_.m_y;
      const double bottom = back_view_.m_y + back_view_.m_height;
      if (box.m_y < top) {
        back_scroll_target_ = std::max(0.0, back_scroll_target_ -
                                                (top - box.m_y) - back_line_);
      } else if (box.m_y + box.m_height * 2.5 > bottom) {
        back_scroll_target_ +=
            box.m_y + box.m_height * 2.5 - bottom + back_line_;
      }
      StartAnimation();
      return;
    }
  }
  MoveSelection(delta);
}

bool GameDashboard::ScrollDetails(int steps) {
  if (selection_ < 0 || flip_target_ < 0.5) {
    return false;
  }
  const double max_scroll =
      std::max(0.0, back_content_h_ - back_view_.m_height);
  if (max_scroll <= 0) {
    return false;
  }
  // At either end it reports nothing to do, so Down past the end can turn
  // the card back as it did before the back scrolled.
  const double target = std::clamp(
      back_scroll_target_ + steps * back_line_, 0.0, max_scroll);
  if (std::abs(target - back_scroll_target_) < 0.5) {
    return false;
  }
  back_scroll_target_ = target;
  StartAnimation();
  return true;
}

void GameDashboard::ToggleFlip() { SetFlipped(flip_target_ < 0.5); }

void GameDashboard::SetFlipped(bool flipped) {
  if (selection_ < 0) {
    return;
  }
  if (flipped && flip_target_ < 0.5) {
    back_scroll_ = back_scroll_target_ = 0;
  }
  flip_target_ = flipped ? 1.0 : 0.0;
  if (flipped) {
    EnsureDetails(slots_[selection_]);
  } else {
    SetHoverAward(-1);
  }
  StartAnimation();
}

void GameDashboard::SetPlayer(const wxString& name, const AvatarStyle& style) {
  player_name_ = name;
  avatar_ = style;
  Refresh(false);
}

void GameDashboard::SetConsoleAvatar(
    std::shared_ptr<const ConsoleAvatarModel> model) {
  console_avatar_ = std::move(model);
  console_frame_clock_ = -1;
  Refresh(false);
}

void GameDashboard::SetWallpapers(
    const std::vector<std::filesystem::path>& files) {
  wallpapers_.clear();
  wallpaper_frames_.clear();
  for (const auto& file : files) {
    wxImage image = DecodeImageFile(file);
    if (image.IsOk() && image.GetWidth() > 0 && image.GetHeight() > 0) {
      wallpapers_.push_back(std::move(image));
    }
  }
  Refresh(false);
}

void GameDashboard::SetFollowGameArt(bool follow) {
  follow_game_art_ = follow;
  art_frames_.clear();
  art_wanted_.clear();
  art_shown_.clear();
  art_previous_.clear();
  StartAnimation();
  Refresh(false);
}

void GameDashboard::SetBackgroundArt(uint32_t title_id, uint32_t version,
                                     const std::filesystem::path& art) {
  for (auto& slot : slots_) {
    if (slot.item.title_id == title_id && slot.item.version == version) {
      slot.item.background_art = art;
    }
  }
  Refresh(false);
}

void GameDashboard::AvatarAwardsRecorded(uint32_t title_id,
                                         uint32_t version) {
  for (size_t i = 0; i < slots_.size(); ++i) {
    Slot& slot = slots_[i];
    if (slot.item.title_id != title_id || slot.item.version != version ||
        !slot.details_loaded) {
      continue;
    }
    if (int(i) == selection_) {
      SetHoverAward(-1);
    }
    slot.details_loaded = false;
    slot.award_icons.clear();
    slot.award_assets.clear();
    if (int(i) == selection_ && flip_target_ > 0.5) {
      EnsureDetails(slot);
    }
  }
  Refresh(false);
}

void GameDashboard::SetHoverAward(int award) {
  if (award == hover_award_) {
    return;
  }
  hover_award_ = award;
  if (award < 0) {
    preview_due_ = -1;
    if (preview_avatar_) {
      preview_avatar_.reset();
      console_frame_clock_ = -1;
    }
    preview_label_.clear();
  } else {
    // Built once the pointer rests: sweeping across the row builds none.
    preview_due_ = clock_ + 0.2;
    StartAnimation();
  }
  Refresh(false);
}

void GameDashboard::BuildAwardPreview() {
  preview_due_ = -1;
  const int award = hover_award_;
  std::shared_ptr<const ConsoleAvatarModel> preview;
  wxString label;
  // A secret award isn't shown before it is earned, on the avatar either.
  if (award >= 0 && selection_ >= 0 && award_preview_cb_) {
    Slot& slot = slots_[selection_];
    const auto& list = slot.item.avatar_award_list;
    if (size_t(award) < list.size() &&
        !(list[award].secret && !list[award].earned)) {
      // The STRB is read from the record the first time it's needed.
      static const std::vector<uint8_t> none;
      if (size_t(award) < slot.award_assets.size() &&
          slot.award_assets[award].empty() &&
          !slot.item.award_record_dir.empty()) {
        slot.award_assets[award] = kernel::util::LoadAvatarAwardStrb(
            slot.item.award_record_dir, list[award].asset_id.data());
      }
      const auto& strb = size_t(award) < slot.award_assets.size()
                             ? slot.award_assets[award]
                             : none;
      bool stand_in = false;
      preview = award_preview_cb_(list[award], strb, &stand_in);
      if (preview) {
        label = stand_in ? wxString::Format(_("Trying on: %s (other body)"),
                                            list[award].name)
                         : wxString::Format(_("Trying on: %s"),
                                            list[award].name);
      }
    }
  }
  if (preview != preview_avatar_) {
    preview_avatar_ = std::move(preview);
    preview_started_ = clock_;
    console_frame_clock_ = -1;
  }
  preview_label_ = label;
  Refresh(false);
}

void GameDashboard::EnsureDetails(Slot& slot, const GameDetails* preloaded) {
  if (slot.details_loaded) {
    return;
  }
  slot.details_loaded = true;
  slot.details = preloaded ? *preloaded : LoadGameDetails(slot.item.path);
  if (!preloaded) {
    if (auto info = LoadCatalogInfo(catalog_cache_, slot.item.title_id)) {
      MergeCatalogInfo(slot.details, *info);
    } else if (CatalogInfoWanted(catalog_cache_, slot.item.title_id)) {
      FetchCatalog(slot.item.title_id);
    }
  }

  // The game's own icon, for achievements that have no picture yet.
  if (!slot.item.achievement_list.empty() && !slot.item.icon_path.empty()) {
    const wxBitmapBundle bundle = DecodePngIcon(
        xe::filesystem::ReadAllBytes(slot.item.icon_path), 64);
    if (bundle.IsOk()) {
      slot.title_icon = bundle.GetBitmap(wxSize(64, 64));
    }
  }
  // Achievement icons: the profile keeps an image only for earned ones.
  const auto& achievements = slot.item.achievement_list;
  slot.achievement_icons.assign(achievements.size(), wxBitmap());
  for (size_t i = 0; i < achievements.size(); ++i) {
    if (achievements[i].earned && !achievements[i].image.empty()) {
      const wxBitmapBundle bundle = DecodePngIcon(achievements[i].image, 64);
      if (bundle.IsOk()) {
        slot.achievement_icons[i] = bundle.GetBitmap(wxSize(64, 64));
      }
    }
  }

  // Award icons: the profile keeps an image for earned awards; the rest come
  // from the library's record of the game's AvatarAwards (the icon.png of
  // each award's package), written once in the background when the game was
  // added, so no game is opened here.
  auto& awards = slot.item.avatar_award_list;
  if (slot.award_list_from_record) {
    awards.clear();
    slot.award_list_from_record = false;
  }
  std::vector<kernel::util::GameAvatarAward> packages;
  if (!slot.item.award_record_dir.empty()) {
    if (auto record =
            kernel::util::LoadAvatarAwardsRecord(slot.item.award_record_dir)) {
      packages = std::move(*record);
    }
  }
  // A profile lists a title's awards once the title ran here. Before that
  // (or with a profile from elsewhere) the record says what they are, and an
  // installed item is an earned award.
  if (awards.empty()) {
    for (const auto& package : packages) {
      AvatarAward award;
      std::copy(std::begin(package.asset_id), std::end(package.asset_id),
                award.asset_id.begin());
      award.name = wxString::FromUTF8(package.name);
      if (award.name.empty()) {
        award.name = wxString::FromUTF8(package.package_name);
      }
      award.text = wxString::FromUTF8(package.description);
      award.body = package.asset_id[7] & 0x3;
      award.earned = award_installed_cb_ && award_installed_cb_(award.asset_id);
      awards.push_back(std::move(award));
    }
    slot.award_list_from_record = !awards.empty();
    if (awards.empty()) {
      return;
    }
  }
  slot.award_icons.assign(awards.size(), wxBitmap());
  slot.award_assets.assign(awards.size(), {});
  for (size_t i = 0; i < awards.size(); ++i) {
    const std::vector<uint8_t>* png = nullptr;
    for (const auto& package : packages) {
      if (std::memcmp(package.asset_id, awards[i].asset_id.data(), 16) == 0) {
        if (!package.icon_png.empty()) {
          png = &package.icon_png;
        }
        break;
      }
    }
    if (awards[i].earned && !awards[i].image.empty()) {
      png = &awards[i].image;
    }
    if (png) {
      const wxBitmapBundle bundle = DecodePngIcon(*png, 128);
      if (bundle.IsOk()) {
        slot.award_icons[i] = bundle.GetBitmap(wxSize(128, 128));
      }
    }
  }
}

bool GameDashboard::LoadNextCover() {
  if (selection_ < 0) {
    return false;
  }
  // Nearest first, alternating sides, two at a time so that a fast scroll
  // doesn't queue covers it has long passed.
  int pending = 0;
  for (const auto& slot : slots_) {
    pending += slot.cover_pending ? 1 : 0;
  }
  for (int d = 0; d <= kSideCards + 1 && pending < 2; ++d) {
    for (int sign : {1, -1}) {
      const int i = selection_ + sign * d;
      if (i >= 0 && i < int(slots_.size()) && !slots_[i].cover_loaded &&
          !slots_[i].cover_pending && pending < 2) {
        Slot& slot = slots_[i];
        slot.cover_pending = true;
        ++pending;
        auto job = std::make_shared<DecodedCover>();
        job->title_id = slot.item.title_id;
        job->version = slot.item.version;
        job->path = slot.item.path;
        job->cover_cache = cover_cache_;
        job->may_download = cover_auto_download_ &&
                            !covers_fetching_.count(slot.item.title_id);
        job->catalog_cache = catalog_cache_;
        RunInBackground([this, job]() {
          job->details = LoadGameDetails(job->path);
          if (auto info = LoadCatalogInfo(job->catalog_cache, job->title_id)) {
            MergeCatalogInfo(job->details, *info);
          } else {
            job->wants_catalog =
                CatalogInfoWanted(job->catalog_cache, job->title_id);
          }
          std::filesystem::path cover_path = job->details.cover_path;
          if (cover_path.empty() && !job->cover_cache.empty() &&
              ui::CanDownloadCover(job->title_id)) {
            std::error_code ec;
            auto downloaded =
                DownloadedCoverPath(job->cover_cache, job->title_id);
            if (std::filesystem::is_regular_file(downloaded, ec)) {
              cover_path = std::move(downloaded);
            } else {
              job->wants_download =
                  job->may_download &&
                  !CoverRecentlyMissing(job->cover_cache, job->title_id);
            }
          }
          if (!cover_path.empty()) {
            wxImage image = CoverFront(DecodeImageFile(cover_path));
            if (image.IsOk() && image.GetHeight() > 0) {
              const int h = std::min(kCoverWorkHeight, image.GetHeight());
              const int w =
                  std::max(1, image.GetWidth() * h / image.GetHeight());
              image.Rescale(w, h, wxIMAGE_QUALITY_HIGH);
              job->cover = ImageData::From(image);
              job->reflection = ImageData::From(MakeReflection(image));
            }
          }
          CallAfter([this, job]() { OnCoverDecoded(job); });
        });
      }
      if (d == 0) {
        break;
      }
    }
  }
  return pending > 0;
}

void GameDashboard::OnCoverDecoded(const std::shared_ptr<DecodedCover>& job) {
  for (auto& slot : slots_) {
    if (slot.item.title_id != job->title_id ||
        slot.item.version != job->version || slot.item.path != job->path) {
      continue;
    }
    slot.cover_pending = false;
    if (slot.cover_loaded) {
      break;
    }
    slot.cover_loaded = true;
    EnsureDetails(slot, &job->details);
    if (job->wants_download && cover_auto_download_) {
      FetchCover(job->title_id, cover_choice_[job->title_id]);
    }
    if (job->wants_catalog) {
      FetchCatalog(job->title_id);
    }
    const wxImage cover = job->cover.ToImage();
    if (cover.IsOk()) {
      slot.cover = wxBitmap(cover);
      slot.reflection = wxBitmap(job->reflection.ToImage());
    } else if (slot.cover.IsOk()) {
      // Art shown before (a download being replaced): keep it.
    } else {
      slot.cover = MakeFallbackCover(slot);
      slot.reflection = wxBitmap(MakeReflection(slot.cover.ConvertToImage()));
    }
    Refresh(false);
    break;
  }
  StartAnimation();
}

wxBitmap GameDashboard::MakeFallbackCover(const Slot& slot) const {
  const int h = kCoverWorkHeight / 2;
  const int w = int(h * kCoverAspect);
  wxBitmap bitmap(w, h, 32);
  bitmap.UseAlpha();
  {
    wxMemoryDC dc(bitmap);
    std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
    const wxColour accent = AccentFor(slot.item.title_id);
    gc->SetBrush(gc->CreateLinearGradientBrush(
        0, 0, w, h, WithAlpha(accent, 255),
        wxColour(accent.Red() / 5, accent.Green() / 5, accent.Blue() / 5)));
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->DrawRectangle(0, 0, w, h);
    // Diagonal sheen bands, the generated cover's only ornament.
    gc->SetBrush(gc->CreateBrush(wxBrush(wxColour(255, 255, 255, 18))));
    for (int i = -2; i < 6; ++i) {
      auto band = gc->CreatePath();
      const double x = i * w * 0.35;
      band.MoveToPoint(x, h);
      band.AddLineToPoint(x + w * 0.12, h);
      band.AddLineToPoint(x + w * 0.12 + h * 0.6, 0);
      band.AddLineToPoint(x + h * 0.6, 0);
      band.CloseSubpath();
      gc->FillPath(band);
    }

    const int icon = int(w * 0.5);
    wxBitmapBundle art = DecodePngIcon(
        xe::filesystem::ReadAllBytes(slot.item.icon_path), icon, 1.0);
    const double icon_y = h * 0.16;
    if (art.IsOk()) {
      FillRoundRect(gc.get(),
                    wxRect2DDouble((w - icon) / 2.0 - 6, icon_y - 6, icon + 12,
                                   icon + 12),
                    10, wxColour(0, 0, 0, 90));
      gc->DrawBitmap(art.GetBitmap(wxSize(icon, icon)), (w - icon) / 2.0,
                     icon_y, icon, icon);
    }
    gc->SetFont(MakeFont(h * 0.065, true), kText);
    const auto lines = WrapText(gc.get(), slot.item.title, w * 0.84, 4);
    double y = icon_y + icon + h * 0.08;
    for (const auto& line : lines) {
      double tw = 0, th = 0;
      gc->GetTextExtent(line, &tw, &th);
      gc->DrawText(line, (w - tw) / 2, y);
      y += th * 1.1;
    }
  }
  return bitmap;
}

wxRect2DDouble GameDashboard::CenterCardRect() const {
  const wxSize size = GetClientSize();
  const double ch = std::min(size.y * 0.56, size.x * 0.40 / kCoverAspect);
  const double cw = ch * kCoverAspect;
  const double cx = size.x * 0.5;
  const double cy = size.y * 0.46;
  return wxRect2DDouble(cx - cw / 2, cy - ch / 2, cw, ch);
}

bool GameDashboard::PlaceCard(int index, Placement& out) const {
  const double d = index - scroll_;
  const double ad = std::abs(d);
  if (ad > kSideCards + 0.5) {
    return false;
  }
  const wxRect2DDouble center = CenterCardRect();
  const double cw = center.m_width;
  const double ch = center.m_height;
  // The turned card widens to fit its back; the neighbours make room.
  const double open = index == selection_ ? Smooth(flip_) : 0.0;
  const double spread = Smooth(flip_) * cw * 0.40;

  double scale;
  double offset;
  const double first = cw * 0.5 + cw * 0.62 * 0.5 + cw * 0.10 + spread;
  if (ad < 1.0) {
    scale = Lerp(1.0, 0.62, ad);
    offset = first * ad;
  } else {
    scale = std::max(0.36, 0.62 - 0.07 * (ad - 1));
    offset = first + (ad - 1) * cw * 0.50;
  }
  const double w = cw * scale * (1.0 + 0.85 * open);
  // The turned card also grows taller, half up and half down, so more of
  // its back shows before it has to scroll.
  const double extra = ch * scale * 0.22 * open;
  const double h = ch * scale + extra;
  const double x = center.m_x + cw / 2 + (d < 0 ? -offset : offset) - w / 2;
  // Smaller cards sit lower, as if further back on the same floor.
  const double y = center.m_y + (ch - ch * scale) * 0.75 - extra * 0.5;
  out.rect = wxRect2DDouble(x, y, w, h);
  out.depth = ad;
  return true;
}

int GameDashboard::HitTestCard(const wxPoint& point) const {
  // Front-most first: the centre card overlaps its neighbours.
  int best = -1;
  double best_depth = 1e9;
  for (int i = 0; i < int(slots_.size()); ++i) {
    Placement p;
    if (!PlaceCard(i, p)) {
      continue;
    }
    if (p.rect.Contains(wxPoint2DDouble(point.x, point.y)) &&
        p.depth < best_depth) {
      best = i;
      best_depth = p.depth;
    }
  }
  return best;
}

wxRect GameDashboard::AvatarRect() const {
  const wxSize size = GetClientSize();
  const int h = int(size.y * 0.68);
  const int w = int(h * 0.5);
  const int bottom = int(size.y * 0.90);
  return wxRect(int(size.x * 0.025), bottom - h, w, h);
}

void GameDashboard::SetAvatarTurn(double rate) {
  turn_rate_ = std::clamp(rate, -1.0, 1.0);
  StartAnimation();
}

void GameDashboard::StartAnimation() {
  last_tick_ = std::chrono::steady_clock::now();
  if (!timer_.IsRunning() || timer_.GetInterval() != 16) {
    timer_.Start(16);
  }
}

void GameDashboard::OnTimer() {
  const auto now = std::chrono::steady_clock::now();
  const double dt = std::min(
      0.1, std::chrono::duration<double>(now - last_tick_).count());
  last_tick_ = now;
  clock_ += dt;
  // The avatar waves while the pointer is on it.
  const double wave_target = avatar_hover_ ? 1.0 : 0.0;
  wave_ += std::clamp(wave_target - wave_, -dt * 3.0, dt * 3.0);
  // The stick turns the avatar about a turn and a half a second at full
  // tilt. Let go for a few seconds, it turns back the short way to face the
  // carousel, and its sway comes back.
  constexpr double kPi = 3.14159265358979323846;
  constexpr double kTurnBackAfter = 3.0;
  if (turn_rate_ != 0.0) {
    turn_yaw_ = std::remainder(turn_yaw_ + turn_rate_ * dt * 4.0, 2.0 * kPi);
    turn_idle_ = 0.0;
  } else {
    turn_idle_ += dt;
    if (turn_idle_ > kTurnBackAfter) {
      turn_yaw_ *= std::exp(-dt * 2.0);
      if (std::abs(turn_yaw_) < 0.001) {
        turn_yaw_ = 0.0;
      }
    }
  }
  const double sway_target = turn_idle_ > kTurnBackAfter ? 1.0 : 0.0;
  sway_ += std::clamp(sway_target - sway_, -dt * 1.5, dt * 1.5);

  if (!IsShownOnScreen()) {
    timer_.Start(250);
    return;
  }

  bool moving = false;
  if (selection_ >= 0) {
    const double target = selection_;
    const double delta = target - scroll_;
    if (std::abs(delta) > 0.001) {
      scroll_ += delta * std::min(1.0, dt * 11.0);
      moving = true;
    } else {
      scroll_ = target;
    }
  }
  {
    const double max_scroll =
        std::max(0.0, back_content_h_ - back_view_.m_height);
    back_scroll_target_ = std::clamp(back_scroll_target_, 0.0, max_scroll);
    const double delta = back_scroll_target_ - back_scroll_;
    if (std::abs(delta) > 0.5) {
      back_scroll_ += delta * std::min(1.0, dt * 14.0);
      moving = true;
    } else {
      back_scroll_ = back_scroll_target_;
    }
  }
  if (flip_ != flip_target_) {
    const double step = dt * 2.8;
    flip_ = flip_ < flip_target_ ? std::min(flip_target_, flip_ + step)
                                 : std::max(flip_target_, flip_ - step);
    moving = true;
  }
  if (LoadNextCover()) {
    moving = true;
  }
  if (preview_due_ >= 0 && clock_ >= preview_due_) {
    BuildAwardPreview();
  }
  UpdateBackgroundArt();
  if (clock_ - art_changed_ < 0.7 || clock_ - resized_at_ < 0.4) {
    moving = true;
  }

  Refresh(false);
  // The avatar sways while idle, which needs far fewer frames.
  const int interval = moving ? 16 : 50;
  if (timer_.GetInterval() != interval) {
    timer_.Start(interval);
  }
}

void GameDashboard::UpdateBackgroundArt() {
  if (!follow_game_art_) {
    return;
  }
  const wxSize size = GetClientSize();
  // Scaled again for a new size once the resize settles; until then the old
  // frames are stretched.
  if (size != art_size_ && clock_ - resized_at_ > 0.3 && size.x > 0 &&
      size.y > 0) {
    art_frames_.clear();
    art_size_ = size;
  }
  // The background follows the carousel once it stops, so a quick scroll
  // doesn't decode every game it passes.
  const bool settled =
      selection_ < 0 || std::abs(scroll_ - selection_) < 0.05;
  if (settled) {
    art_wanted_ = selection_ >= 0 ? slots_[selection_].item.background_art
                                  : std::filesystem::path();
  }
  if (!art_wanted_.empty() && !art_frames_.count(art_wanted_) &&
      std::find(art_pending_.begin(), art_pending_.end(), art_wanted_) ==
          art_pending_.end() &&
      art_size_.x > 0) {
    art_pending_.push_back(art_wanted_);
    const auto path = art_wanted_;
    const wxSize at = art_size_;
    RunInBackground([this, path, at]() {
      auto data = std::make_shared<ImageData>(
          ImageData::From(CoverWindow(DecodeImageFile(path), at)));
      CallAfter([this, path, at, data]() {
        art_pending_.erase(
            std::remove(art_pending_.begin(), art_pending_.end(), path),
            art_pending_.end());
        if (at != art_size_) {
          return;
        }
        // Keep the shown ones and drop the rest past a few.
        if (art_frames_.size() > 6) {
          for (auto it = art_frames_.begin(); it != art_frames_.end();) {
            it = it->first == art_shown_ || it->first == art_previous_
                     ? std::next(it)
                     : art_frames_.erase(it);
          }
        }
        const wxImage image = data->ToImage();
        art_frames_[path] = image.IsOk() ? wxBitmap(image) : wxBitmap();
        Refresh(false);
      });
    });
  }
  // Fade to the wanted art once it is decoded (or to none).
  if (art_wanted_ != art_shown_ &&
      (art_wanted_.empty() || art_frames_.count(art_wanted_))) {
    art_previous_ = art_shown_;
    art_shown_ = art_wanted_;
    art_changed_ = clock_;
  }
}

void GameDashboard::OnPaint(wxPaintEvent&) {
  wxAutoBufferedPaintDC dc(this);
  Render(dc);
}

void GameDashboard::Render(wxDC& dc) {
  std::unique_ptr<wxGraphicsContext> gc;
  if (auto* memory = wxDynamicCast(&dc, wxMemoryDC)) {
    gc.reset(wxGraphicsContext::Create(*memory));
  } else if (auto* window = wxDynamicCast(&dc, wxWindowDC)) {
    gc.reset(wxGraphicsContext::Create(*window));
  }
  if (!gc) {
    return;
  }
  gc->SetAntialiasMode(wxANTIALIAS_DEFAULT);
  gc->SetInterpolationQuality(wxINTERPOLATION_GOOD);
  const wxSize size = GetClientSize();
  DrawBackground(gc.get(), size);

  if (slots_.empty()) {
    gc->SetFont(MakeFont(size.y * 0.035, false), kTextDim);
    double y = size.y * 0.45;
    for (const auto& line : WrapText(gc.get(), empty_text_, size.x * 0.6, 3)) {
      double tw = 0, th = 0;
      gc->GetTextExtent(line, &tw, &th);
      gc->DrawText(line, (size.x - tw) / 2, y);
      y += th * 1.2;
    }
    DrawHud(gc.get(), size);
    DrawPlayer(gc.get());
    return;
  }

  // Back to front.
  std::vector<std::pair<double, int>> order;
  for (int i = 0; i < int(slots_.size()); ++i) {
    Placement p;
    if (PlaceCard(i, p)) {
      order.emplace_back(p.depth, i);
    }
  }
  std::sort(order.begin(), order.end(),
            [](const auto& a, const auto& b) { return a.first > b.first; });

  for (const auto& [depth, index] : order) {
    Placement p;
    PlaceCard(index, p);
    Slot& slot = slots_[index];
    const bool selected = index == selection_;
    const wxRect2DDouble& r = p.rect;

    gc->PushState();
    if (selected && flip_ > 0.0) {
      // Turn about the vertical axis: squeeze to an edge, swap faces.
      const double angle = Smooth(flip_) * kPi;
      const double sx = std::max(0.002, std::abs(std::cos(angle)));
      const double pop = 1.0 + 0.06 * std::sin(angle);
      const double cx = r.m_x + r.m_width / 2;
      const double cy = r.m_y + r.m_height / 2;
      gc->Translate(cx, cy);
      gc->Scale(sx * pop, pop);
      gc->Translate(-cx, -cy);
    }
    if (selected && flip_ > 0.5) {
      DrawCardBack(gc.get(), slot, r);
    } else {
      DrawCardFront(gc.get(), slot, r, selected);
    }
    // Cards further out fade into the background.
    const double dim = std::min(0.7, depth * 0.32);
    if (dim > 0.01) {
      FillRoundRect(gc.get(), r, r.m_width * 0.03,
                    wxColour(4, 6, 12, int(dim * 255)));
    }
    gc->PopState();
  }

  // Title of the selected card under the carousel, while it is face up.
  if (selection_ >= 0 && flip_ < 0.5) {
    const Slot& slot = slots_[selection_];
    const wxRect2DDouble c = CenterCardRect();
    const double base = c.m_y + c.m_height + size.y * 0.035;
    const double alpha = 1.0 - Smooth(flip_ * 2);
    gc->SetFont(MakeFont(size.y * 0.038, true),
                WithAlpha(kText, int(alpha * 255)));
    // A long title is cut to the room between the avatar and the edge.
    const auto title_lines = WrapText(gc.get(), slot.item.title,
                                      size.x * 0.56, 1);
    const wxString title =
        title_lines.empty() ? wxString() : title_lines.front();
    double tw = 0, th = 0;
    gc->GetTextExtent(title.empty() ? wxString("M") : title, &tw, &th);
    gc->DrawText(title, (size.x - tw) / 2, base);

    // The game's genre (from its info.toml or the marketplace), how far it
    // runs when that's known, and where it is in the row.
    wxString sub = wxString::Format("%d / %zu", selection_ + 1, slots_.size());
    if (slot.item.compat_known) {
      sub = slot.item.compat_label + "   " + sub;
    }
    if (slot.details_loaded && !slot.details.genre.empty()) {
      sub = wxString::FromUTF8(ShortGenres(slot.details.genre)) +
            wxString::FromUTF8("   \xc2\xb7   ") + sub;
    }
    gc->SetFont(MakeFont(size.y * 0.022, false),
                WithAlpha(kTextDim, int(alpha * 255)));
    double sw = 0, sh = 0;
    gc->GetTextExtent(sub, &sw, &sh);
    // The coloured dot only says something when the state is known.
    const double dot = slot.item.compat_known ? sh * 0.6 : 0;
    const double sx = (size.x - sw - dot * 1.8) / 2;
    if (dot > 0) {
      gc->SetPen(*wxTRANSPARENT_PEN);
      gc->SetBrush(gc->CreateBrush(
          wxBrush(WithAlpha(slot.item.compat_colour, int(alpha * 255)))));
      gc->DrawEllipse(sx, base + th * 1.25 + (sh - dot) / 2, dot, dot);
    }
    gc->DrawText(sub, sx + dot * 1.8, base + th * 1.25);
  }

  DrawHud(gc.get(), size);
  DrawPlayer(gc.get());
}

void GameDashboard::DrawBackground(wxGraphicsContext* gc,
                                   const wxSize& size) const {
  gc->SetPen(*wxTRANSPARENT_PEN);
  gc->SetBrush(
      gc->CreateLinearGradientBrush(0, 0, 0, size.y, kBgTop, kBgBottom));
  gc->DrawRectangle(0, 0, size.x, size.y);

  // A theme: its wallpapers in turn, each held a while and faded into the
  // next, darkened so the cards and text stay readable.
  if (!wallpapers_.empty() && size.x > 0 && size.y > 0) {
    // Scaled again once a resize settles; stretched until then.
    if (wallpaper_frames_.size() != wallpapers_.size() ||
        (wallpaper_size_ != size && clock_ - resized_at_ > 0.3)) {
      wallpaper_frames_.clear();
      for (const auto& image : wallpapers_) {
        wallpaper_frames_.emplace_back(CoverWindow(image, size));
      }
      wallpaper_size_ = size;
    }
    constexpr double kHold = 30.0, kFade = 2.0;
    const size_t n = wallpaper_frames_.size();
    const double t = clock_ / kHold;
    const size_t current = size_t(t) % n;
    const double into = (t - std::floor(t)) * kHold;
    gc->DrawBitmap(wallpaper_frames_[current], 0, 0, size.x, size.y);
    if (n > 1 && into > kHold - kFade) {
      const double a = (into - (kHold - kFade)) / kFade;
      gc->BeginLayer(a);
      gc->DrawBitmap(wallpaper_frames_[(current + 1) % n], 0, 0, size.x,
                     size.y);
      gc->EndLayer();
    }
    gc->SetBrush(gc->CreateLinearGradientBrush(
        0, 0, 0, size.y, wxColour(6, 10, 20, 110), wxColour(4, 6, 12, 190)));
    gc->DrawRectangle(0, 0, size.x, size.y);
  }

  // The selected game's own background, faded in over the last one.
  if (follow_game_art_ && size.x > 0 && size.y > 0) {
    auto frame = [this](const std::filesystem::path& path) -> const wxBitmap* {
      auto it = path.empty() ? art_frames_.end() : art_frames_.find(path);
      return it != art_frames_.end() && it->second.IsOk() ? &it->second
                                                          : nullptr;
    };
    const double fade = std::clamp((clock_ - art_changed_) / 0.6, 0.0, 1.0);
    const wxBitmap* previous = fade < 1.0 ? frame(art_previous_) : nullptr;
    const wxBitmap* shown = frame(art_shown_);
    if (previous) {
      gc->BeginLayer(1.0 - fade);
      gc->DrawBitmap(*previous, 0, 0, size.x, size.y);
      gc->EndLayer();
    }
    if (shown) {
      gc->BeginLayer(fade);
      gc->DrawBitmap(*shown, 0, 0, size.x, size.y);
      gc->EndLayer();
    }
    if (previous || shown) {
      const double a = std::max(previous ? 1.0 - fade : 0.0,
                                shown ? fade : 0.0);
      gc->BeginLayer(a);
      gc->SetBrush(gc->CreateLinearGradientBrush(0, 0, 0, size.y,
                                                 wxColour(6, 10, 20, 110),
                                                 wxColour(4, 6, 12, 190)));
      gc->DrawRectangle(0, 0, size.x, size.y);
      gc->EndLayer();
    }
  }

  // A slow glow drifting behind the carousel, tinted by the selected title.
  const wxColour accent =
      selection_ >= 0 ? AccentFor(slots_[selection_].item.title_id)
                      : wxColour(70, 140, 255);
  const double gx = size.x * (0.5 + 0.08 * std::sin(clock_ * 0.25));
  const double gy = size.y * 0.45;
  const double radius = size.x * 0.55;
  gc->SetBrush(gc->CreateRadialGradientBrush(gx, gy, gx, gy, radius,
                                             WithAlpha(accent, 46),
                                             WithAlpha(accent, 0)));
  gc->DrawRectangle(0, 0, size.x, size.y);

  // Floor line the cards stand on, and a faint horizon grid.
  const wxRect2DDouble c = CenterCardRect();
  const double floor_y = c.m_y + c.m_height;
  gc->SetBrush(gc->CreateLinearGradientBrush(
      0, floor_y, 0, size.y, wxColour(255, 255, 255, 14),
      wxColour(255, 255, 255, 0)));
  gc->DrawRectangle(0, floor_y, size.x, size.y - floor_y);
  wxGraphicsPenInfo pen(wxColour(255, 255, 255, 10));
  pen.Width(1);
  gc->SetPen(gc->CreatePen(pen));
  for (int i = 1; i < 8; ++i) {
    const double y = floor_y + (size.y - floor_y) * (i / 8.0) * (i / 8.0);
    gc->StrokeLine(0, y, size.x, y);
  }
}

void GameDashboard::DrawCardFront(wxGraphicsContext* gc, const Slot& slot,
                                  const wxRect2DDouble& r,
                                  bool selected) const {
  const double radius = r.m_width * 0.03;
  // Drop shadow.
  FillRoundRect(gc,
                wxRect2DDouble(r.m_x + r.m_width * 0.03,
                               r.m_y + r.m_height * 0.025, r.m_width,
                               r.m_height),
                radius, wxColour(0, 0, 0, 110));

  gc->PushState();
  gc->Clip(wxRegion(wxRect(int(r.m_x), int(r.m_y), int(r.m_width),
                           int(r.m_height))));
  if (slot.cover.IsOk()) {
    // Fill the card, cropping whichever side overflows.
    const double bw = slot.cover.GetWidth();
    const double bh = slot.cover.GetHeight();
    const double s = std::max(r.m_width / bw, r.m_height / bh);
    const double dw = bw * s;
    const double dh = bh * s;
    gc->DrawBitmap(slot.cover, r.m_x + (r.m_width - dw) / 2,
                   r.m_y + (r.m_height - dh) / 2, dw, dh);
  } else {
    FillRoundRect(gc, r, radius, wxColour(40, 46, 60));
  }
  // Glossy highlight across the top.
  gc->SetPen(*wxTRANSPARENT_PEN);
  gc->SetBrush(gc->CreateLinearGradientBrush(
      r.m_x, r.m_y, r.m_x + r.m_width * 0.6, r.m_y + r.m_height * 0.6,
      wxColour(255, 255, 255, 46), wxColour(255, 255, 255, 0)));
  gc->DrawRectangle(r.m_x, r.m_y, r.m_width, r.m_height);
  gc->PopState();

  // Reflection on the floor, as wide as the card and a fifth of its height.
  if (slot.reflection.IsOk()) {
    const double rh = r.m_height * 0.22;
    gc->DrawBitmap(slot.reflection, r.m_x, r.m_y + r.m_height + 3, r.m_width,
                   rh);
  }

  if (selected) {
    // A pulsing frame marks the focused card.
    const double pulse = 0.6 + 0.4 * std::sin(clock_ * 3.0);
    wxGraphicsPenInfo pen(
        WithAlpha(AccentFor(slot.item.title_id), int(140 + 100 * pulse)));
    pen.Width(std::max(2.0, r.m_width * 0.012));
    gc->SetPen(gc->CreatePen(pen));
    gc->SetBrush(*wxTRANSPARENT_BRUSH);
    const double g = pen.GetWidth() * 0.5;
    gc->DrawRoundedRectangle(r.m_x - g, r.m_y - g, r.m_width + 2 * g,
                             r.m_height + 2 * g, radius + g);
  } else if (int(&slot - slots_.data()) == hover_card_) {
    wxGraphicsPenInfo pen(wxColour(255, 255, 255, 90));
    pen.Width(2);
    gc->SetPen(gc->CreatePen(pen));
    gc->SetBrush(*wxTRANSPARENT_BRUSH);
    gc->DrawRoundedRectangle(r.m_x, r.m_y, r.m_width, r.m_height, radius);
  }
}

// Fades an icon box and puts a small padlock in its corner, for what is not
// earned yet.
static void DrawLocked(wxGraphicsContext* gc, const wxRect2DDouble& box) {
  const double icon = box.m_width;
  FillRoundRect(gc, box, icon * 0.12, wxColour(8, 10, 18, 150));
  const double lw = icon * 0.26;
  const double lx = box.m_x + icon - lw - icon * 0.06;
  const double ly = box.m_y + icon - lw - icon * 0.04;
  wxGraphicsPenInfo pen(wxColour(230, 230, 235, 220));
  pen.Width(std::max(1.0, icon * 0.035));
  gc->SetPen(gc->CreatePen(pen));
  gc->SetBrush(*wxTRANSPARENT_BRUSH);
  auto shackle = gc->CreatePath();
  shackle.AddArc(lx + lw / 2, ly + lw * 0.45, lw * 0.28, kPi, 0, true);
  gc->StrokePath(shackle);
  gc->SetPen(*wxTRANSPARENT_PEN);
  FillRoundRect(gc, wxRect2DDouble(lx, ly + lw * 0.42, lw, lw * 0.58),
                lw * 0.12, wxColour(230, 230, 235, 220));
}

void GameDashboard::DrawCardBack(wxGraphicsContext* gc, Slot& slot,
                                 const wxRect2DDouble& r) {
  EnsureDetails(slot);
  const Item& item = slot.item;
  const GameDetails& det = slot.details;
  const wxColour accent = AccentFor(item.title_id);
  const double radius = r.m_height * 0.025;

  FillRoundRect(gc,
                wxRect2DDouble(r.m_x + r.m_height * 0.02,
                               r.m_y + r.m_height * 0.02, r.m_width,
                               r.m_height),
                radius, wxColour(0, 0, 0, 120));
  gc->SetPen(*wxTRANSPARENT_PEN);
  gc->SetBrush(gc->CreateLinearGradientBrush(
      r.m_x, r.m_y, r.m_x, r.m_y + r.m_height, wxColour(30, 38, 56),
      wxColour(16, 20, 30)));
  gc->DrawRoundedRectangle(r.m_x, r.m_y, r.m_width, r.m_height, radius);
  // Accent spine down the left edge.
  gc->SetBrush(gc->CreateLinearGradientBrush(
      r.m_x, r.m_y, r.m_x, r.m_y + r.m_height, accent,
      WithAlpha(accent, 60)));
  gc->DrawRoundedRectangle(r.m_x, r.m_y, r.m_height * 0.014, r.m_height,
                           radius * 0.5);

  // One text line of body copy, from the width: the turned card is taller
  // than the cover, and the extra height is room for more lines, not for
  // bigger ones.
  const double unit = r.m_width / (1.85 * kCoverAspect * 26.0);
  const double pad = unit * 1.3;
  double x = r.m_x + pad * 1.2;
  double y = r.m_y + pad;
  const double right = r.m_x + r.m_width - pad;
  const double bottom = r.m_y + r.m_height - pad;

  // Thumbnail of the front.
  const double thumb_h = unit * 7.8;
  const double thumb_w = thumb_h * kCoverAspect;
  if (slot.cover.IsOk()) {
    const double bw = slot.cover.GetWidth();
    const double bh = slot.cover.GetHeight();
    const double s = std::min(thumb_w / bw, thumb_h / bh);
    gc->DrawBitmap(slot.cover, x, y, bw * s, bh * s);
  }
  const double text_x = x + thumb_w + pad * 0.8;
  const double text_w = right - text_x;

  double ty = y;
  gc->SetFont(MakeFont(unit * 1.55, true), kText);
  for (const auto& line : WrapText(gc, item.title, text_w, 3)) {
    double tw = 0, th = 0;
    gc->GetTextExtent(line, &tw, &th);
    gc->DrawText(line, text_x, ty);
    ty += th * 1.05;
  }
  ty += unit * 0.2;
  // The ids are for reference; they stay small and out of the way.
  gc->SetFont(MakeFont(unit * 0.75, false), WithAlpha(kTextDim, 150));
  gc->DrawText(wxString::Format(_("Title ID %08X") + wxString::FromUTF8(
                                    "  \xc2\xb7  ") + "v%s",
                                item.title_id, item.version_text),
               text_x, ty);
  ty += unit * 1.3;

  // Compatibility pill, when the state is known.
  if (item.compat_known) {
    gc->SetFont(MakeFont(unit * 0.95, true), wxColour(14, 14, 18));
    double tw = 0, th = 0;
    gc->GetTextExtent(item.compat_label, &tw, &th);
    FillRoundRect(gc,
                  wxRect2DDouble(text_x, ty, tw + unit * 1.4, th + unit * 0.5),
                  (th + unit * 0.5) / 2, item.compat_colour);
    gc->DrawText(item.compat_label, text_x + unit * 0.7, ty + unit * 0.25);
    ty += th + unit * 1.0;
  }

  // Everything under the header scrolls between it and the button hints, so
  // that a long list or description doesn't run into what follows it.
  const double footer_h = unit * 1.9;
  const double view_top = std::max(ty, y + thumb_h) + unit * 0.6;
  const double view_bottom = bottom - footer_h;
  back_view_ = wxRect2DDouble(r.m_x, view_top, r.m_width,
                              std::max(0.0, view_bottom - view_top));
  back_line_ = unit * 1.25;
  gc->PushState();
  gc->Clip(r.m_x, view_top, r.m_width, std::max(0.0, view_bottom - view_top));
  // Room on the right for the scroll bar.
  const double bar_w = unit * 0.35;
  const double content_right = right - bar_w * 2.5;
  const double content_top = view_top + unit * 0.2;
  y = content_top - back_scroll_;

  // Facts, two to a row, only those known.
  std::vector<std::pair<wxString, wxString>> facts;
  auto add = [&facts](const wxString& label, const std::string& value) {
    if (!value.empty()) {
      facts.emplace_back(label, wxString::FromUTF8(value));
    }
  };
  add(_("Genre"), det.genre);
  add(_("Players"), det.players);
  add(_("Kinect"), det.kinect);
  add(_("Developer"), det.developer);
  add(_("Publisher"), det.publisher);
  add(_("Year"), det.year);
  if (item.disc_count > 1) {
    facts.emplace_back(_("Discs"), wxString::Format("%zu", item.disc_count));
  }
  if (!item.last_played.empty()) {
    facts.emplace_back(_("Last played"), item.last_played);
  }
  // With the list, the count goes over the list instead.
  if (!item.achievements.empty() && item.achievement_list.empty()) {
    facts.emplace_back(_("Achievements"), item.achievements);
  }
  if (!item.avatar_awards.empty() && item.avatar_award_list.empty()) {
    facts.emplace_back(_("Avatar awards"), item.avatar_awards);
  }
  const double col_w = (content_right - x) / 2;
  for (size_t i = 0; i < facts.size(); ++i) {
    const double fx = x + (i % 2) * col_w;
    if (i % 2 == 0 && i > 0) {
      y += unit * 2.4;
    }
    gc->SetFont(MakeFont(unit * 0.8, true), WithAlpha(accent, 230));
    gc->DrawText(facts[i].first.Upper(), fx, y);
    gc->SetFont(MakeFont(unit * 1.0, false), kText);
    const auto value = WrapText(gc, facts[i].second, col_w - unit, 1);
    if (!value.empty()) {
      gc->DrawText(value.front(), fx, y + unit * 1.0);
    }
  }
  if (!facts.empty()) {
    y += unit * 2.8;
  }

  // Section heading: a label in the accent colour and a count beside it.
  auto heading = [&](const wxString& label, const wxString& count) {
    gc->SetFont(MakeFont(unit * 0.8, true), WithAlpha(accent, 230));
    gc->DrawText(label.Upper() + (count.empty() ? wxString() : "   " + count),
                 x, y);
    y += unit * 1.2;
  };

  // The avatar awards: a row of icons, earned in colour, the rest faded
  // with a lock, the secret ones not yet earned as a "?" (as the guide
  // shows them), and under it the one the pointer is on.
  award_rects_.clear();
  if (!item.avatar_award_list.empty()) {
    const auto& list = item.avatar_award_list;
    size_t earned = 0;
    for (const auto& award : list) {
      earned += award.earned ? 1 : 0;
    }
    heading(_("Avatar awards"),
            wxString::Format(_("%zu of %zu earned"), earned, list.size()));
    // As large as the row allows, down to a size that stays legible; past
    // that, more rows.
    const double gap = unit * 0.35;
    const double width = content_right - x;
    double icon = std::min(unit * 3.0,
                           (width + gap) / double(list.size()) - gap);
    icon = std::max(icon, unit * 2.2);
    const size_t per_row =
        std::max<size_t>(1, size_t((width + gap) / (icon + gap)));
    const size_t rows = (list.size() + per_row - 1) / per_row;
    const double row_y = y;
    for (size_t i = 0; i < list.size(); ++i) {
      const double ix = x + double(i % per_row) * (icon + gap);
      y = row_y + double(i / per_row) * (icon + gap);
      const auto& award = list[i];
      const wxRect2DDouble box(ix, y, icon, icon);
      award_rects_.push_back(box);
      FillRoundRect(gc, box, icon * 0.12, wxColour(255, 255, 255, 18));
      const bool hidden = award.secret && !award.earned;
      const wxBitmap* bitmap =
          i < slot.award_icons.size() && slot.award_icons[i].IsOk()
              ? &slot.award_icons[i]
              : nullptr;
      if (hidden || !bitmap) {
        gc->SetFont(MakeFont(icon * 0.5, true),
                    hidden ? kTextDim : WithAlpha(kText, 200));
        const wxString glyph =
            hidden ? wxString("?") : award.name.Left(1).Upper();
        double gw = 0, gh = 0;
        gc->GetTextExtent(glyph, &gw, &gh);
        gc->DrawText(glyph, ix + (icon - gw) / 2, y + (icon - gh) / 2);
      } else {
        gc->DrawBitmap(*bitmap, ix + icon * 0.04, y + icon * 0.04,
                       icon * 0.92, icon * 0.92);
      }
      if (!award.earned) {
        DrawLocked(gc, box);
      }
      if (int(i) == hover_award_) {
        wxGraphicsPenInfo pen(accent);
        pen.Width(std::max(1.5, unit * 0.12));
        gc->SetPen(gc->CreatePen(pen));
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
        gc->DrawRoundedRectangle(ix, y, icon, icon, icon * 0.12);
      }
    }
    y = row_y + double(rows) * (icon + gap) - gap + unit * 0.5;
    if (hover_award_ >= 0 && size_t(hover_award_) < list.size()) {
      const auto& award = list[hover_award_];
      const bool hidden = award.secret && !award.earned;
      wxString title = hidden ? _("Secret award") : award.name;
      wxString info;
      switch (award.body) {
        case 1:
          info = _("Masculine");
          break;
        case 2:
          info = _("Feminine");
          break;
        case 3:
          info = _("Both");
          break;
        default:
          break;
      }
      if (award.earned) {
        info += (info.empty() ? wxString() : wxString::FromUTF8("  \xc2\xb7  ")) +
                (award.date.empty() ? _("Earned")
                                    : wxString::Format(_("Earned on %s"),
                                                       award.date));
      }
      gc->SetFont(MakeFont(unit * 0.95, true), kText);
      gc->DrawText(title, x, y);
      if (!info.empty()) {
        double tw = 0, th = 0;
        gc->GetTextExtent(title, &tw, &th);
        gc->SetFont(MakeFont(unit * 0.8, false), kTextDim);
        gc->DrawText("  " + info, x + tw, y + unit * 0.12);
      }
      y += unit * 1.15;
      gc->SetFont(MakeFont(unit * 0.85, false), kTextDim);
      const wxString text =
          hidden ? _("Unlock it to learn more.") : award.text;
      for (const auto& line : WrapText(gc, text, content_right - x, 2)) {
        gc->DrawText(line, x, y);
        y += unit * 1.05;
      }
    } else {
      gc->SetFont(MakeFont(unit * 0.8, false, true), kTextDim);
      gc->DrawText(_("Point at an award to see it and try it on."), x, y);
      y += unit * 1.05;
    }
    y += unit * 1.0;
  }

  // The achievements, one row each: icon, name and gamerscore, and the
  // description under the name. Locked ones are faded with a padlock and the
  // secret ones keep their name to themselves, as the console's guide does.
  if (!item.achievement_list.empty()) {
    const auto& list = item.achievement_list;
    size_t earned = 0;
    uint32_t score = 0, score_total = 0;
    for (const auto& achievement : list) {
      earned += achievement.earned ? 1 : 0;
      score += achievement.earned ? achievement.gamerscore : 0;
      score_total += achievement.gamerscore;
    }
    heading(_("Achievements"),
            wxString::Format(_("%zu of %zu unlocked"), earned, list.size()) +
                wxString::FromUTF8("  \xc2\xb7  ") +
                wxString::Format("%u / %u G", score, score_total));
    const double icon = unit * 2.4;
    const double text_left = x + icon + unit * 0.7;
    const double text_room = content_right - text_left;
    for (size_t i = 0; i < list.size(); ++i) {
      const auto& achievement = list[i];
      const bool hidden = achievement.secret && !achievement.earned;
      const double row_top = y;
      // Rows wholly outside the view are only measured.
      const bool visible = row_top < view_bottom && row_top + icon * 2 > view_top;
      const wxRect2DDouble box(x, y, icon, icon);
      if (visible) {
        FillRoundRect(gc, box, icon * 0.12, wxColour(255, 255, 255, 18));
        const wxBitmap* bitmap = i < slot.achievement_icons.size() &&
                                         slot.achievement_icons[i].IsOk()
                                     ? &slot.achievement_icons[i]
                                     : nullptr;
        // The profile keeps an achievement's own picture only once it is
        // earned; until then the game's icon stands in, faded under the
        // padlock, and a secret one also gets a "?".
        if (!bitmap && slot.title_icon.IsOk()) {
          bitmap = &slot.title_icon;
        }
        if (bitmap) {
          gc->DrawBitmap(*bitmap, x + icon * 0.04, y + icon * 0.04,
                         icon * 0.92, icon * 0.92);
        }
        if (!bitmap || hidden) {
          gc->SetFont(MakeFont(icon * 0.5, true),
                      bitmap ? kText : kTextDim);
          const wxString glyph =
              hidden ? wxString("?") : achievement.name.Left(1).Upper();
          double gw = 0, gh = 0;
          gc->GetTextExtent(glyph, &gw, &gh);
          if (bitmap) {
            FillRoundRect(gc, box, icon * 0.12, wxColour(8, 10, 18, 120));
          }
          gc->DrawText(glyph, x + (icon - gw) / 2, y + (icon - gh) / 2);
        }
        if (!achievement.earned) {
          DrawLocked(gc, box);
        }
      }
      // Gamerscore on the right of the name.
      const wxString points = wxString::Format("%u G", achievement.gamerscore);
      gc->SetFont(MakeFont(unit * 0.9, true),
                  achievement.earned ? WithAlpha(accent, 255) : kTextDim);
      double pw = 0, ph = 0;
      gc->GetTextExtent(points, &pw, &ph);
      if (visible) {
        gc->DrawText(points, content_right - pw, y);
      }
      gc->SetFont(MakeFont(unit * 0.95, true),
                  achievement.earned ? kText : WithAlpha(kText, 190));
      const wxString name = hidden ? _("Secret achievement") : achievement.name;
      const auto name_line = WrapText(gc, name, text_room - pw - unit, 1);
      if (visible && !name_line.empty()) {
        gc->DrawText(name_line.front(), text_left, y);
      }
      double ly = y + unit * 1.15;
      gc->SetFont(MakeFont(unit * 0.82, false), kTextDim);
      wxString text = hidden ? _("Keep playing to unlock it.")
                             : achievement.text;
      if (achievement.earned) {
        text += (text.empty() ? wxString()
                              : wxString::FromUTF8("  \xc2\xb7  ")) +
                (achievement.date.empty()
                     ? _("Unlocked")
                     : wxString::Format(_("Unlocked on %s"), achievement.date));
      }
      for (const auto& line : WrapText(gc, text, text_room, 3)) {
        if (visible) {
          gc->DrawText(line, text_left, ly);
        }
        ly += unit * 1.0;
      }
      y = std::max(row_top + icon, ly) + unit * 0.55;
    }
    y += unit * 0.6;
  } else if (item.achievements.empty() && item.title_id != 0) {
    heading(_("Achievements"), wxString());
    gc->SetFont(MakeFont(unit * 0.85, false, true), kTextDim);
    for (const auto& line :
         WrapText(gc,
                  _("Play it once with a profile signed in to list its "
                    "achievements here."),
                  content_right - x, 3)) {
      gc->DrawText(line, x, y);
      y += unit * 1.05;
    }
    y += unit * 1.0;
  }

  // The description, then the emulation note.
  wxString description = wxString::FromUTF8(det.description);
  if (description.empty()) {
    description =
        _("No description yet. Put an info.toml next to the game "
          "(descricao, genero, jogadores...) to fill this side.");
  } else {
    heading(_("About"), wxString());
  }
  gc->SetFont(MakeFont(unit * 1.0, false),
              det.description.empty() ? kTextDim : kText);
  for (const auto& line :
       WrapText(gc, description, content_right - x, 1000)) {
    gc->DrawText(line, x, y);
    y += unit * 1.25;
  }
  if (!det.note.empty()) {
    y += unit * 0.6;
    gc->SetFont(MakeFont(unit * 0.85, false, true), kTextDim);
    for (const auto& line :
         WrapText(gc, wxString::FromUTF8(det.note), content_right - x, 1000)) {
      gc->DrawText(line, x, y);
      y += unit * 1.1;
    }
  }
  gc->PopState();

  // How tall the contents came out, for the next frame's limits, and the
  // scroll bar when they don't fit.
  back_content_h_ = y + back_scroll_ - content_top + unit * 0.5;
  const double view_h = view_bottom - view_top;
  if (back_content_h_ > view_h + 1 && view_h > 0) {
    const double track_x = right - bar_w;
    FillRoundRect(gc, wxRect2DDouble(track_x, view_top, bar_w, view_h),
                  bar_w / 2, wxColour(255, 255, 255, 22));
    const double thumb_h2 = std::max(unit * 1.5, view_h * view_h /
                                                     back_content_h_);
    const double travel = view_h - thumb_h2;
    const double max_scroll = back_content_h_ - view_h;
    const double thumb_y =
        view_top + travel * std::clamp(back_scroll_ / max_scroll, 0.0, 1.0);
    FillRoundRect(gc, wxRect2DDouble(track_x, thumb_y, bar_w, thumb_h2),
                  bar_w / 2, WithAlpha(accent, 200));
    // A fade at the edge where more is hidden.
    if (back_scroll_ < max_scroll - 1) {
      gc->SetPen(*wxTRANSPARENT_PEN);
      gc->SetBrush(gc->CreateLinearGradientBrush(
          r.m_x, view_bottom - unit * 1.5, r.m_x, view_bottom,
          wxColour(16, 20, 30, 0), wxColour(16, 20, 30, 230)));
      gc->DrawRectangle(r.m_x + r.m_height * 0.014, view_bottom - unit * 1.5,
                        r.m_width - r.m_height * 0.014 - bar_w * 2,
                        unit * 1.5);
    }
  }

  const double hint = unit * 1.2;
  double hx = x;
  const double hy = bottom - hint;
  hx = DrawButtonHint(gc, hx, hy, hint, "A", wxColour(96, 200, 90), _("Play"));
  hx = DrawButtonHint(gc, hx, hy, hint, "B", wxColour(220, 70, 60),
                      _("Turn back"));
  if (back_content_h_ > view_h + 1) {
    hx = DrawButtonHint(gc, hx, hy, hint, wxString::FromUTF8("\xe2\x86\x95"),
                        wxColour(200, 200, 210), _("Scroll"));
  }
  if (!award_rects_.empty()) {
    DrawButtonHint(gc, hx, hy, hint, wxString::FromUTF8("\xe2\x86\x94"),
                   wxColour(200, 200, 210), _("Awards"));
  }
}

void GameDashboard::DrawHud(wxGraphicsContext* gc, const wxSize& size) const {
  const double bar = size.y * 0.075;
  const double pad = size.x * 0.025;

  // Top bar: wordmark left, clock right.
  gc->SetPen(*wxTRANSPARENT_PEN);
  gc->SetBrush(gc->CreateLinearGradientBrush(0, 0, 0, bar,
                                             wxColour(0, 0, 0, 120),
                                             wxColour(0, 0, 0, 0)));
  gc->DrawRectangle(0, 0, size.x, bar);
  gc->SetFont(MakeFont(bar * 0.42, true), kText);
  double tw = 0, th = 0;
  gc->GetTextExtent("KIXENIA", &tw, &th);
  const double ty = (bar - th) / 2;
  // The application's icon in front of the name.
  static const wxBitmap logo = [] {
    wxMemoryInputStream stream(embedded_app_icon::_256_png_data,
                               embedded_app_icon::_256_png_size);
    wxImage image(stream, wxBITMAP_TYPE_PNG);
    if (image.IsOk()) {
      image.Rescale(96, 96, wxIMAGE_QUALITY_HIGH);
    }
    return image.IsOk() ? wxBitmap(image) : wxBitmap();
  }();
  if (logo.IsOk()) {
    gc->DrawBitmap(logo, pad - th * 0.2, ty - th * 0.15, th * 1.25, th * 1.25);
  } else {
    gc->SetBrush(gc->CreateBrush(wxBrush(wxColour(80, 170, 255))));
    gc->DrawRoundedRectangle(pad, ty + th * 0.15, th * 0.7, th * 0.7,
                             th * 0.18);
  }
  gc->SetFont(MakeFont(bar * 0.42, true), kText);
  gc->DrawText("KIXENIA", pad + th * 1.1, ty);
  gc->SetFont(MakeFont(bar * 0.30, false), kTextDim);
  double lw = 0, lh = 0;
  gc->GetTextExtent(_("Library"), &lw, &lh);
  gc->DrawText(_("Library"), pad + th * 1.1 + tw + th * 0.6,
               ty + (th - lh) * 0.7);
  const double tabs_left = pad + th * 1.1 + tw + th * 0.6 + lw + bar * 0.8;

  const wxDateTime now = wxDateTime::Now();
  const wxString clock = now.Format("%H:%M");
  const wxString date = now.Format("%d/%m");
  gc->SetFont(MakeFont(bar * 0.40, true), kText);
  gc->GetTextExtent(clock, &tw, &th);
  gc->DrawText(clock, size.x - pad - tw, (bar - th) / 2);
  gc->SetFont(MakeFont(bar * 0.28, false), kTextDim);
  double dw = 0, dh = 0;
  gc->GetTextExtent(date, &dw, &dh);
  gc->DrawText(date, size.x - pad - tw - dw - bar * 0.3,
               (bar - th) / 2 + (th - dh) * 0.7);
  const double tabs_right = size.x - pad - tw - dw - bar * 1.1;

  // The categories, as tabs between the two: the chosen one filled in the
  // accent colour. When they don't all fit, the row slides to keep the
  // chosen one in view and fades out at the cut edges.
  category_rects_.clear();
  if (categories_.size() > 1 && tabs_right - tabs_left > bar * 3) {
    const double tab_h = bar * 0.52;
    const double tab_y = (bar - tab_h) / 2;
    const double gap = bar * 0.15;
    gc->SetFont(MakeFont(tab_h * 0.55, true), kText);
    std::vector<double> widths;
    double total = 0;
    for (const auto& label : categories_) {
      double w = 0, h = 0;
      gc->GetTextExtent(label, &w, &h);
      widths.push_back(w + tab_h * 1.1);
      total += widths.back() + gap;
    }
    const double room = tabs_right - tabs_left;
    double offset = 0;
    if (total > room) {
      double before = 0;
      for (int i = 0; i < category_; ++i) {
        before += widths[i] + gap;
      }
      // The chosen tab about a third of the way in.
      offset = std::clamp(before - room / 3, 0.0, total - room);
    }
    gc->PushState();
    gc->Clip(tabs_left, 0, room, bar);
    const wxColour accent(80, 170, 255);
    double x = tabs_left - offset;
    for (size_t i = 0; i < categories_.size(); ++i) {
      const wxRect2DDouble box(x, tab_y, widths[i], tab_h);
      category_rects_.push_back(box);
      const bool chosen = int(i) == category_;
      if (box.m_x + box.m_width > tabs_left && box.m_x < tabs_right) {
        // A tab cut by an edge of the row fades out towards it.
        const double shown = std::min(box.m_x + box.m_width - tabs_left,
                                      tabs_right - box.m_x);
        const double alpha = std::clamp(shown / box.m_width, 0.0, 1.0);
        auto faded = [alpha](const wxColour& c) {
          return wxColour(c.Red(), c.Green(), c.Blue(),
                          int(c.Alpha() * alpha * alpha));
        };
        FillRoundRect(gc, box, tab_h / 2,
                      faded(chosen ? accent : wxColour(255, 255, 255, 22)));
        gc->SetFont(MakeFont(tab_h * 0.55, chosen),
                    faded(chosen ? wxColour(10, 14, 22) : kTextDim));
        double w = 0, h = 0;
        gc->GetTextExtent(categories_[i], &w, &h);
        gc->DrawText(categories_[i], x + (widths[i] - w) / 2,
                     tab_y + (tab_h - h) / 2);
      }
      x += widths[i] + gap;
    }
    gc->PopState();
  }

  // Bottom bar: control hints.
  const double bottom_bar = size.y * 0.07;
  const double by = size.y - bottom_bar;
  gc->SetBrush(gc->CreateLinearGradientBrush(0, by, 0, size.y,
                                             wxColour(0, 0, 0, 0),
                                             wxColour(0, 0, 0, 140)));
  gc->DrawRectangle(0, by, size.x, bottom_bar);
  const double hint = bottom_bar * 0.42;
  const double hy = by + (bottom_bar - hint) / 2;
  // Right-aligned: the avatar owns the bottom-left corner.
  std::vector<std::tuple<wxString, wxColour, wxString>> hints = {
      {"A", wxColour(96, 200, 90), _("Play")},
      {"Y", wxColour(240, 196, 60), _("Details")},
      {"X", wxColour(70, 140, 240), _("Avatar")},
      {wxString::FromUTF8("\xe2\x86\x94"), wxColour(200, 200, 210),
       _("Browse")}};
  if (categories_.size() > 1) {
    hints.push_back({"LB RB", wxColour(110, 116, 128), _("Categories")});
  }
  double total = 0;
  gc->SetFont(MakeFont(hint * 0.62, false), kText);
  for (const auto& h : hints) {
    double w = 0, hh = 0;
    const double key_w = HintKeyWidth(gc, hint, std::get<0>(h));
    gc->SetFont(MakeFont(hint * 0.62, false), kText);
    gc->GetTextExtent(std::get<2>(h), &w, &hh);
    total += key_w + hint * 0.3 + w + hint * 1.2;
  }
  double hx = size.x - pad - total;
  for (const auto& h : hints) {
    hx = DrawButtonHint(gc, hx, hy, hint, std::get<0>(h), std::get<1>(h),
                        std::get<2>(h));
  }
}

void GameDashboard::DrawPlayer(wxGraphicsContext* gc) const {
  const wxRect r = AvatarRect();
  // Shade the corner so the figure reads against the covers behind it.
  {
    const double vx = r.x + r.width / 2.0;
    const double vy = r.y + r.height * 0.6;
    const double vr = r.height * 0.55;
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(gc->CreateRadialGradientBrush(
        vx, vy, vx, vy, vr, wxColour(kBgBottom.Red(), kBgBottom.Green(),
                                     kBgBottom.Blue(), 235),
        wxColour(kBgBottom.Red(), kBgBottom.Green(), kBgBottom.Blue(), 0)));
    gc->DrawRectangle(vx - vr, vy - vr, vr * 2, vr * 2);
  }
  // Pedestal glow.
  const double cx = r.x + r.width / 2.0;
  const double floor = r.y + r.height;
  gc->SetPen(*wxTRANSPARENT_PEN);
  gc->SetBrush(gc->CreateRadialGradientBrush(
      cx, floor, cx, floor, r.width * 0.9,
      wxColour(80, 170, 255, avatar_hover_ ? 120 : 70),
      wxColour(80, 170, 255, 0)));
  gc->DrawEllipse(cx - r.width * 0.9, floor - r.width * 0.25, r.width * 1.8,
                  r.width * 0.5);

  // A gentle sway towards the carousel and back.
  const double yaw =
      0.45 + 0.35 * sway_ * std::sin(clock_ * 0.6) + turn_yaw_;
  const ConsoleAvatarModel* model =
      preview_avatar_ ? preview_avatar_.get() : console_avatar_.get();
  // Where the name plate sits: over the head, which the console avatar's
  // frame leaves well below the top of the corner.
  double head_top = r.y;
  if (model) {
    // About 20 frames a second is enough for the idle motion, and keeps the
    // carousel smooth. An award being tried on plays its animation from the
    // start, and gets room to the sides: an animated prop's root walks (the
    // Pixar Adventurer's ball reaches past the figure).
    const int width = preview_avatar_ ? int(r.width * 1.8) : r.width;
    const double frame_x = cx - width / 2.0;
    const double time = preview_avatar_ ? clock_ - preview_started_ : clock_;
    const wxSize size(std::max(4, width), std::max(4, r.height));
    if (console_frame_clock_ < 0 || size != console_frame_size_ ||
        clock_ - console_frame_clock_ > 0.05) {
      double ground = 0, scale = 1;
      const wxImage image = RenderConsoleAvatar(
          *model, size.x, size.y, time, yaw, wave_, &ground, &scale);
      console_frame_ = wxBitmap(image);
      console_frame_size_ = size;
      console_frame_clock_ = clock_;
      console_ground_ = ground;
      console_scale_ = scale;
    }
    const double gy = r.y + console_ground_;
    const double k = console_scale_;
    head_top = gy - k * ConsoleAvatarHeight(*model);
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(gc->CreateRadialGradientBrush(cx, gy, cx, gy, k * 0.3,
                                               wxColour(0, 0, 0, 110),
                                               wxColour(0, 0, 0, 0)));
    gc->DrawEllipse(cx - k * 0.3, gy - k * 0.06, k * 0.6, k * 0.12);
    gc->DrawBitmap(console_frame_, frame_x, r.y, size.x, size.y);
  } else {
    DrawAvatar(gc, wxRect2DDouble(r.x, r.y, r.width, r.height), avatar_,
               clock_, yaw, wave_);
  }

  // Name plate over the head.
  const wxString name = player_name_.empty() ? _("Player") : player_name_;
  // The name plate keeps the size it had when the figure was half as tall.
  const double fh = r.height * 0.0375;
  gc->SetFont(MakeFont(fh, true), kText);
  double tw = 0, th = 0;
  gc->GetTextExtent(name, &tw, &th);
  const double plate_w = tw + fh * 1.4;
  const double plate_h = th + fh * 0.5;
  const double px = cx - plate_w / 2;
  const double py = std::max(double(r.y) - plate_h, head_top - plate_h - fh * 0.8);
  FillRoundRect(gc, wxRect2DDouble(px, py, plate_w, plate_h), plate_h / 2,
                wxColour(10, 14, 24, 200));
  wxGraphicsPenInfo pen(wxColour(80, 170, 255, avatar_hover_ ? 230 : 120));
  pen.Width(1.5);
  gc->SetPen(gc->CreatePen(pen));
  gc->SetBrush(*wxTRANSPARENT_BRUSH);
  gc->DrawRoundedRectangle(px, py, plate_w, plate_h, plate_h / 2);
  gc->DrawText(name, px + fh * 0.7, py + fh * 0.25);

  // What the avatar is trying on, under its feet.
  if (preview_avatar_ && !preview_label_.empty()) {
    gc->SetFont(MakeFont(fh * 0.8, true), kText);
    double lw = 0, lh = 0;
    gc->GetTextExtent(preview_label_, &lw, &lh);
    const double lx = cx - lw / 2 - fh * 0.6;
    const double ly = floor + fh * 0.5;
    FillRoundRect(gc, wxRect2DDouble(lx, ly, lw + fh * 1.2, lh + fh * 0.4),
                  (lh + fh * 0.4) / 2, wxColour(10, 14, 24, 200));
    gc->DrawText(preview_label_, lx + fh * 0.6, ly + fh * 0.2);
  }

  // The console avatar is the profile's: a double click edits it, so that a
  // stray click doesn't open the editor.
  if (avatar_hover_ && avatar_clicked_cb_) {
    const wxString hint = console_avatar_ ? _("Double-click to edit")
                                          : _("Click to customize");
    gc->SetFont(MakeFont(fh * 0.8, false), kTextDim);
    double hw = 0, hh = 0;
    gc->GetTextExtent(hint, &hw, &hh);
    gc->DrawText(hint, cx - hw / 2, floor + fh * 0.6);
  }
}

void GameDashboard::OnMouse(wxMouseEvent& event) {
  const wxPoint pos = event.GetPosition();
  const bool on_avatar = AvatarRect().Inflate(FromDIP(10)).Contains(pos);
  if (event.GetEventType() == wxEVT_LEAVE_WINDOW) {
    avatar_hover_ = false;
    hover_card_ = -1;
    Refresh(false);
    return;
  }
  if (event.GetEventType() == wxEVT_MOTION) {
    // The award under the pointer, on a card fully turned over.
    int award = -1;
    if (flip_ > 0.99 &&
        back_view_.Contains(wxPoint2DDouble(pos.x, pos.y))) {
      for (size_t i = 0; i < award_rects_.size(); ++i) {
        if (award_rects_[i].Contains(wxPoint2DDouble(pos.x, pos.y))) {
          award = int(i);
          break;
        }
      }
    }
    SetHoverAward(award);
    const int card = on_avatar ? -1 : HitTestCard(pos);
    if (on_avatar != avatar_hover_ || card != hover_card_) {
      avatar_hover_ = on_avatar;
      hover_card_ = card;
      SetCursor(on_avatar || card >= 0 ? wxCursor(wxCURSOR_HAND)
                                       : wxNullCursor);
      Refresh(false);
    }
    return;
  }
  if (event.GetEventType() == wxEVT_MOUSEWHEEL) {
    // A step per notch; a touchpad's small deltas add up to one.
    const int notch = event.GetWheelDelta() > 0 ? event.GetWheelDelta() : 120;
    const bool horizontal = event.GetWheelAxis() == wxMOUSE_WHEEL_HORIZONTAL;
    wheel_rotation_ += horizontal ? -event.GetWheelRotation()
                                  : event.GetWheelRotation();
    while (std::abs(wheel_rotation_) >= notch) {
      const int step = wheel_rotation_ > 0 ? -1 : 1;
      wheel_rotation_ += step * notch;
      // On a turned card the wheel reads down its back.
      if (!horizontal && flip_target_ > 0.5) {
        ScrollDetails(step * 3);
      } else {
        MoveSelection(step);
      }
    }
    return;
  }
  SetFocus();
  if (event.GetEventType() == wxEVT_LEFT_DOWN) {
    for (size_t i = 0; i < category_rects_.size(); ++i) {
      if (category_rects_[i].Contains(wxPoint2DDouble(pos.x, pos.y))) {
        if (int(i) != category_ && category_changed_cb_) {
          category_changed_cb_(int(i));
        }
        return;
      }
    }
  }
  if (on_avatar) {
    const wxEventType opens =
        console_avatar_ ? wxEVT_LEFT_DCLICK : wxEVT_LEFT_DOWN;
    if (event.GetEventType() == opens && avatar_clicked_cb_) {
      // Opening a modal dialog from inside a mouse handler confuses GTK's
      // grab; let the click finish first.
      CallAfter([this]() {
        if (avatar_clicked_cb_) {
          avatar_clicked_cb_();
        }
      });
    }
    return;
  }
  // A right click on an award of the turned card: wear it.
  if (event.GetEventType() == wxEVT_RIGHT_UP && hover_award_ >= 0 &&
      selection_ >= 0 && award_wear_cb_) {
    const auto& list = slots_[selection_].item.avatar_award_list;
    if (size_t(hover_award_) < list.size()) {
      const AvatarAward award = list[hover_award_];
      wxMenu menu;
      const int wear_id = wxWindow::NewControlId();
      menu.Append(wear_id, award.earned
                               ? _("Wear on the avatar")
                               : _("Wear on the avatar (earn it first)"));
      menu.Enable(wear_id, award.earned);
      if (GetPopupMenuSelectionFromUser(menu, pos) == wear_id) {
        award_wear_cb_(award);
      }
      return;
    }
  }
  const int card = HitTestCard(pos);
  if (card < 0) {
    // Away from the cards: the menu of the dashboard itself (its
    // background).
    if (event.GetEventType() == wxEVT_RIGHT_UP && context_menu_cb_) {
      context_menu_cb_(-1);
    }
    return;
  }
  if (event.GetEventType() == wxEVT_LEFT_DOWN) {
    click_flipped_ = card == selection_;
    if (card == selection_) {
      ToggleFlip();
    } else {
      SetSelection(card);
    }
  } else if (event.GetEventType() == wxEVT_LEFT_DCLICK) {
    if (card == selection_) {
      // The first click of the pair turned the card when it was already in
      // front; undo that. One that brought a card to the front didn't.
      if (click_flipped_) {
        ToggleFlip();
      }
      click_flipped_ = false;
      if (activated_cb_) {
        activated_cb_(card);
      }
    }
  } else if (event.GetEventType() == wxEVT_RIGHT_UP) {
    if (card != selection_) {
      SetSelection(card);
    }
    if (context_menu_cb_) {
      context_menu_cb_(card);
    }
  }
}

void GameDashboard::OnKeyDown(wxKeyEvent& event) {
  switch (event.GetKeyCode()) {
    case WXK_LEFT:
    case WXK_NUMPAD_LEFT:
      Navigate(-1);
      break;
    case WXK_RIGHT:
    case WXK_NUMPAD_RIGHT:
      Navigate(1);
      break;
    case WXK_PAGEUP:
      if (!ScrollDetails(-8)) {
        MoveSelection(-kSideCards);
      }
      break;
    case WXK_PAGEDOWN:
      if (!ScrollDetails(8)) {
        MoveSelection(kSideCards);
      }
      break;
    case WXK_HOME:
      SetSelection(0);
      break;
    case WXK_END:
      SetSelection(int(slots_.size()) - 1);
      break;
    case WXK_UP:
    case WXK_NUMPAD_UP:
      if (!ScrollDetails(-2)) {
        SetFlipped(true);
      }
      break;
    case WXK_DOWN:
    case WXK_NUMPAD_DOWN:
      // Down reads on while the back has more; past that it turns back.
      if (!ScrollDetails(2)) {
        SetFlipped(false);
      }
      break;
    case WXK_BACK:
      SetFlipped(false);
      break;
    case WXK_SPACE:
    case 'Y':
    case 'I':
      ToggleFlip();
      break;
    case WXK_TAB:
      if (categories_.size() > 1 && category_changed_cb_) {
        const int count = int(categories_.size());
        const int step = event.ShiftDown() ? -1 : 1;
        category_changed_cb_(((category_ + step) % count + count) % count);
      }
      break;
    case WXK_RETURN:
    case WXK_NUMPAD_ENTER:
      if (selection_ >= 0 && activated_cb_) {
        activated_cb_(selection_);
      }
      break;
    case 'X':
      if (avatar_clicked_cb_) {
        avatar_clicked_cb_();
      }
      break;
    case WXK_ESCAPE:
      if (flip_target_ > 0.5) {
        ToggleFlip();
      } else {
        event.Skip();
      }
      break;
    default:
      event.Skip();
      break;
  }
}

}  // namespace ui
}  // namespace xe
