/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/game_list_panel_wx.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <unordered_map>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/datetime.h>
#include <wx/dcclient.h>
#include <wx/dcmemory.h>
#include <wx/filedlg.h>
#include <wx/font.h>
#include <wx/image.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/stattext.h>

#include "third_party/fmt/include/fmt/format.h"
#include "third_party/tomlplusplus/toml.hpp"
#include "xenia/app/emulator_window.h"
#include "xenia/app/game_compat_db.h"
#include "xenia/base/chrono.h"
#include "xenia/base/cvar.h"
#include "xenia/base/chrono_steady_cast.h"
#include "xenia/base/filesystem.h"
#include "xenia/base/logging.h"
#include "xenia/base/title_order.h"
#include "xenia/config.h"
#include "xenia/emulator.h"
#include "xenia/hid/input_system.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/xam/avatar_outfits.h"
#include "xenia/kernel/xam/profile_manager.h"
#include "xenia/kernel/xam/user_tracker.h"
#include "xenia/kernel/xam/user_profile.h"
#include "xenia/kernel/util/game_avatar_awards.h"
#include "xenia/kernel/xam/xam_avatar_assets.h"
#include "xenia/kernel/xam/xam_state.h"
#include "xenia/kernel/xam/xdbf/gpd_info_profile.h"
#include "xenia/ui/avatar_editor_dialog_wx.h"
#include "xenia/ui/compat_display_wx.h"
#include "xenia/ui/console_avatar_editor_wx.h"
#include "xenia/ui/console_avatar_wx.h"
#include "xenia/ui/icon_decode.h"
#include "xenia/kernel/util/avatar_award.h"
#include "xenia/vfs/avatar_item_package.h"
#include "xenia/vfs/devices/xcontent_container_device.h"

// <windows.h> renames GetCharWidth to GetCharWidthW, which hides wxDC's.
#ifdef GetCharWidth
#undef GetCharWidth
#endif

DEFINE_bool(library_dashboard, true,
            "Show the game library as the dashboard carousel (box covers that "
            "turn over to show details, with the player's avatar) instead of "
            "the card grid.",
            "UI");
DEFINE_string(library_sort, "title",
              "Order of the game library: \"title\" (alphabetical, ignoring "
              "case, accents and a leading The/A/An), \"last_played\" or "
              "\"status\". Saved when changed in the library.",
              "UI");
DEFINE_bool(library_sort_descending, false,
            "Reverse the order of the game library.", "UI");
DEFINE_bool(dashboard_download_covers, true,
            "Download box art for games that have no cover file of their own, "
            "from XboxUnity and the Xbox 360 marketplace like Aurora does. "
            "Kept under kixenia/covers in the storage folder.",
            "UI");

namespace xe {
namespace app {

namespace {

// Card art edge in logical DIPs at 96 DPI; the constructor converts to device
// pixels via FromDIP() for the current monitor. Stored art is 64x64, so this
// upscales.
constexpr int kCardArtSize = 96;

// Arrows are glyphs, not prose, so they stay out of the catalog.
wxString SortArrow(bool descending) {
  return wxString::FromUTF8(descending ? "\xe2\x86\x93" : "\xe2\x86\x91");
}

std::string ToLower(std::string_view s) {
  std::string out(s);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  return out;
}

// Antialiased filled circle used as the compatibility badge on a card.
wxBitmap MakeCompatBall(CompatState state, int size_px) {
  const float radius = size_px * 0.42f;
  wxColour color = CompatColor(state);
  wxImage image(size_px, size_px);
  image.SetAlpha();
  unsigned char* rgb = image.GetData();
  unsigned char* alpha = image.GetAlpha();
  std::memset(alpha, 0, static_cast<size_t>(size_px) * size_px);
  const float cx = size_px * 0.5f;
  const float cy = size_px * 0.5f;
  for (int y = 0; y < size_px; ++y) {
    for (int x = 0; x < size_px; ++x) {
      float dx = x + 0.5f - cx;
      float dy = y + 0.5f - cy;
      float d = std::sqrt(dx * dx + dy * dy);
      float a = std::clamp(radius - d + 0.5f, 0.0f, 1.0f);
      if (a > 0.0f) {
        size_t pi = (static_cast<size_t>(y) * size_px + x) * 3;
        rgb[pi + 0] = color.Red();
        rgb[pi + 1] = color.Green();
        rgb[pi + 2] = color.Blue();
        alpha[y * size_px + x] = static_cast<unsigned char>(a * 255.0f + 0.5f);
      }
    }
  }
  return wxBitmap(image);
}

}  // namespace

GameListPanel::GameListPanel(wxWindow* parent, EmulatorWindow* emulator_window)
    : wxPanel(parent, wxID_ANY), emulator_window_(emulator_window) {
  splitter_ =
      new wxSplitterWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxSP_LIVE_UPDATE | wxSP_THIN_SASH);
  list_side_ = new wxPanel(splitter_, wxID_ANY);
  info_panel_ = new GameInfoPanel(splitter_, emulator_window);
  info_panel_->SetLibraryChangedCallback([this]() { Reload(); });
  info_panel_->SetCloseCallback([this]() {
    info_pane_closed_ = true;
    ShowInfoPane(false);
  });

  search_ = new wxSearchCtrl(list_side_, wxID_ANY);
  search_->ShowCancelButton(true);
  search_->SetDescriptiveText(_("Search games..."));
  {
    wxFont f = search_->GetFont();
    f.Scale(1.4f);
    search_->SetFont(f);
  }

  category_choice_ = new wxChoice(list_side_, wxID_ANY);
  category_choice_->SetToolTip(
      _("Show one category of the library (LB and RB on the controller)"));
  sort_choice_ = new wxChoice(list_side_, wxID_ANY);
  sort_choice_->Append(_("Last Played"));
  sort_choice_->Append(_("Title"));
  sort_choice_->Append(_("Status"));
  if (cvars::library_sort == "last_played") {
    sort_key_ = SortKey::kLastPlayed;
  } else if (cvars::library_sort == "status") {
    sort_key_ = SortKey::kStatus;
  } else {
    sort_key_ = SortKey::kTitle;
  }
  sort_descending_ = cvars::library_sort_descending;
  sort_choice_->SetSelection(sort_key_ == SortKey::kLastPlayed ? 0
                             : sort_key_ == SortKey::kTitle    ? 1
                                                               : 2);
  sort_dir_button_ =
      new wxButton(list_side_, wxID_ANY, SortArrow(sort_descending_),
                   wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
  sort_dir_button_->SetToolTip(_("Reverse the sort order"));
  dashboard_mode_ = cvars::library_dashboard;
  view_button_ = new wxButton(list_side_, wxID_ANY, wxEmptyString);
  view_button_->SetToolTip(
      _("Switch between the dashboard and the card grid"));

  // Card art is expressed in logical DIPs; the grid draws bitmaps at device
  // resolution, so everything downstream of here builds them at scale 1.
  icon_size_px_ = FromDIP(kCardArtSize);
  not_played_placeholder_ =
      ui::MakeTextPlaceholder(_("Not\nplayed"), icon_size_px_, 1.0)
          .GetBitmap(wxSize(icon_size_px_, icon_size_px_));
  const int ball_size_px = std::max(FromDIP(10), icon_size_px_ / 5);
  for (size_t i = 0; i < compat_balls_.size(); ++i) {
    compat_balls_[i] =
        MakeCompatBall(static_cast<CompatState>(i), ball_size_px);
  }

  grid_ = new ui::GameGrid(list_side_, icon_size_px_);
  grid_->SetPlaceholder(not_played_placeholder_);
  grid_->SetMinSize(wxSize(0, 0));
  grid_->SetSelectionChangedCallback(
      [this](bool clicked) { OnSelectionChanged(clicked); });
  pane_open_timer_.Bind(wxEVT_TIMER,
                        [this](wxTimerEvent&) { RefreshInfoPane(); });
  grid_->SetActivatedCallback([this](int index) { OnItemActivated(index); });
  grid_->SetContextMenuCallback(
      [this](int index, const wxPoint&) { OnItemContextMenu(index); });

  dashboard_ = new ui::GameDashboard(list_side_);
  dashboard_->SetMinSize(wxSize(0, 0));
  dashboard_->SetSelectionChangedCallback([this]() {
    // The grid stays the record of what is selected; the dashboard drives it.
    const int index = dashboard_->GetSelection();
    grid_->SetSelection(index, /*notify=*/false);
    if (const Entry* entry = SelectedEntry()) {
      selected_key_ = entry->key();
    }
  });
  dashboard_->SetActivatedCallback(
      [this](int index) { OnItemActivated(index); });
  dashboard_->SetContextMenuCallback(
      [this](int index) { OnItemContextMenu(index); });
  dashboard_->SetAvatarClickedCallback([this]() { OpenAvatarEditor(); });
  dashboard_->SetCategoryChangedCallback(
      [this](int index) { SelectCategory(size_t(index)); });
  dashboard_->SetCatalogFetchedCallback([this](uint32_t title_id) {
    catalog_.erase(title_id);
    if (!category_timer_.IsRunning()) {
      category_timer_.StartOnce(1000);
    }
  });
  category_timer_.Bind(wxEVT_TIMER,
                       [this](wxTimerEvent&) { RebuildCategories(); });
  dashboard_->SetAwardInstalledCallback(
      [this](const std::array<uint8_t, 16>& asset_id) {
        return IsAvatarItemInstalled(asset_id);
      });
  dashboard_->SetAwardWearCallback(
      [this](const ui::GameDashboard::AvatarAward& award) {
        WearAvatarAward(award);
      });
  dashboard_->SetAwardPreviewCallback(
      [this](const ui::GameDashboard::AvatarAward& award,
             const std::vector<uint8_t>& strb, bool* stand_in) {
        return PreviewAvatarAward(award, strb, stand_in);
      });
  dashboard_->Hide();

  // Derive sizes from the panel's actual font so the layout grows with the
  // user's text-scaling setting instead of clipping at fixed pixels.
  wxClientDC dc(this);
  dc.SetFont(GetFont());
  const int char_w = dc.GetCharWidth();

  search_->Bind(wxEVT_TEXT, &GameListPanel::OnSearch, this);
  search_->Bind(wxEVT_SEARCH_CANCEL,
                [this](wxCommandEvent&) { search_->Clear(); });
  category_choice_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
    SelectCategory(size_t(std::max(0, category_choice_->GetSelection())));
  });
  sort_choice_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
    switch (sort_choice_->GetSelection()) {
      case 1:
        sort_key_ = SortKey::kTitle;
        sort_descending_ = false;
        break;
      case 2:
        sort_key_ = SortKey::kStatus;
        sort_descending_ = false;
        break;
      default:
        sort_key_ = SortKey::kLastPlayed;
        sort_descending_ = true;
        break;
    }
    OnSortChanged();
  });
  sort_dir_button_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    sort_descending_ = !sort_descending_;
    OnSortChanged();
  });
  view_button_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    SetDashboardMode(!dashboard_mode_);
    OVERRIDE_PERSIST_bool(library_dashboard, dashboard_mode_);
  });

  loading_panel_ = new wxPanel(list_side_, wxID_ANY);
  {
    auto* loading_sizer = new wxBoxSizer(wxVERTICAL);
    loading_sizer->AddStretchSpacer(1);
    auto* loading_label =
        new wxStaticText(loading_panel_, wxID_ANY, _("Loading titles..."));
    wxFont loading_font = loading_label->GetFont();
    loading_font.Scale(1.2f);
    loading_label->SetFont(loading_font);
    loading_sizer->Add(loading_label, 0, wxALIGN_CENTER_HORIZONTAL);
    loading_sizer->AddStretchSpacer(1);
    loading_panel_->SetSizer(loading_sizer);
  }
  grid_->Hide();

  auto* search_row = new wxBoxSizer(wxHORIZONTAL);
  search_row->Add(search_, wxSizerFlags(1).Expand());
  search_row->Add(category_choice_,
                  wxSizerFlags().CenterVertical().Border(wxLEFT, 4));
  search_row->Add(sort_choice_,
                  wxSizerFlags().CenterVertical().Border(wxLEFT, 4));
  search_row->Add(sort_dir_button_,
                  wxSizerFlags().CenterVertical().Border(wxLEFT, 2));
  search_row->Add(view_button_,
                  wxSizerFlags().CenterVertical().Border(wxLEFT, 4));

  auto* side_sizer = new wxBoxSizer(wxVERTICAL);
  side_sizer->Add(search_row, wxSizerFlags().Expand().Border(wxALL, 4));
  side_sizer->Add(loading_panel_, wxSizerFlags(1).Expand().Border(
                                      wxLEFT | wxRIGHT | wxBOTTOM, 4));
  side_sizer->Add(
      grid_, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 4));
  side_sizer->Add(dashboard_, wxSizerFlags(1).Expand());
  list_side_->SetSizer(side_sizer);

  // Gravity 0 leaves the sash alone on resize; ApplySashPosition() places it
  // from the pane's share instead, which stays right across fold and unfold.
  splitter_->SetMinimumPaneSize(char_w * 24);
  splitter_->SetSashGravity(0.0);
  splitter_->Bind(
      wxEVT_SPLITTER_SASH_POS_CHANGED, [this](wxSplitterEvent& event) {
        event.Skip();
        const int width = GetClientSize().GetWidth();
        if (in_resize_ || width <= 0) {
          return;
        }
        pane_fraction_ = double(width - event.GetSashPosition()) / width;
      });
  info_panel_->Hide();
  splitter_->Initialize(list_side_);
  SetDashboardMode(dashboard_mode_);

  auto* sizer = new wxBoxSizer(wxVERTICAL);
  sizer->Add(splitter_, wxSizerFlags(1).Expand());
  SetSizer(sizer);

  // wxPanel's default size handler doesn't always relayout reliably when the
  // panel is mounted by AUI — call Layout() explicitly on every size event.
  Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
    in_resize_ = true;
    Layout();
    ApplySashPosition();
    in_resize_ = false;
    event.Skip();
  });
}

void GameListPanel::Reload() {
  entries_.clear();
  auto reveal_list = [this]() {
    loaded_ = true;
    ShowActiveView();
  };
  RefreshPlayer();

  if (!emulator_window_) {
    Repopulate();
    reveal_list();
    return;
  }
  auto* library = emulator_window_->game_library();
  if (!library) {
    Repopulate();
    reveal_list();
    return;
  }

  const auto& games = library->entries();
  entries_.reserve(games.size());
  for (const auto& g : games) {
    Entry e;
    e.title_id = g.title_id;
    e.version = g.version;
    e.title_name = g.name;
    e.last_run_time = g.last_played;
    e.path = g.paths.empty() ? std::filesystem::path{} : g.default_path().path;
    e.discs.reserve(g.paths.size());
    for (const auto& p : g.paths) {
      e.discs.push_back(Disc{p.path});
    }
    entries_.push_back(std::move(e));
  }

  // Per-profile timestamps are cheap; icons are PNG decodes and dominate the
  // load. Apply timestamps now, render the list, then trickle icons in.
  LoadTimestampsFromProfiles();
  catalog_.clear();
  RebuildCategories();
  Repopulate();
  // Every title's genre, publisher and year, for the categories: asked once
  // in the background, a title at a time.
  {
    std::vector<uint32_t> title_ids;
    for (const auto& entry : entries_) {
      title_ids.push_back(entry.title_id);
    }
    dashboard_->PrefetchCatalog(title_ids);
  }
  UpdateSearchPlaceholder();
  RefreshConsoleAvatar();
  LoadDashboardTheme();
  RecordMissingAvatarAwards();
  reveal_list();
}

void GameListPanel::UpdateSearchPlaceholder() {
  if (entries_.empty()) {
    search_->SetDescriptiveText(_("Search games..."));
    return;
  }
  search_->SetDescriptiveText(
      wxString::Format(_("Search %zu games..."), entries_.size()));
}

void GameListPanel::LoadTimestampsFromProfiles() {
  if (!emulator_window_ || !emulator_window_->emulator()) {
    return;
  }
  auto* kernel_state = emulator_window_->emulator()->kernel_state();
  if (!kernel_state) {
    return;
  }
  auto* xam_state = kernel_state->xam_state();
  if (!xam_state) {
    return;
  }
  auto* profile_manager = xam_state->profile_manager();
  if (!profile_manager) {
    return;
  }

  std::unordered_map<uint32_t, size_t> releases_per_title;
  for (const auto& entry : entries_) {
    ++releases_per_title[entry.title_id];
  }

  for (uint8_t user_index = 0; user_index < 4; ++user_index) {
    auto* profile = profile_manager->GetProfile(user_index);
    if (!profile) {
      continue;
    }
    const auto& dashboard = profile->dashboard_gpd();
    if (!dashboard.IsValid()) {
      continue;
    }
    auto title_infos = dashboard.GetTitlesInfo();
    for (auto& entry : entries_) {
      // The GPD records one time per title, so it cannot say which release
      // ran. Take it only where the title has a single release, and only if
      // it beats what we have: a launch from outside the library lands there,
      // and this runs once per profile.
      const bool sole_release = releases_per_title[entry.title_id] == 1;
      for (const auto& info : title_infos) {
        if (!sole_release || info->title_id != entry.title_id ||
            !info->last_played.is_valid()) {
          continue;
        }
        auto last_played_tp =
            chrono::WinSystemClock::to_sys(info->last_played.to_time_point());
        const time_t last_played =
            std::chrono::system_clock::to_time_t(last_played_tp);
        if (last_played > entry.last_run_time) {
          entry.last_run_time = last_played;
        }
        break;
      }
      // Avatar awards: the title GPD lists them by name once the title has
      // run here; the dashboard record has the counts from anywhere.
      const auto awards = profile->GetTitleAvatarAwards(entry.title_id);
      uint32_t possible = awards.possible;
      uint32_t earned = awards.earned_count;
      for (const auto& info : title_infos) {
        if (info->title_id == entry.title_id) {
          possible = std::max<uint32_t>(possible,
                                        info->all_avatar_awards.possible);
          earned = std::max<uint32_t>(earned, info->all_avatar_awards.earned);
          break;
        }
      }
      if (possible > entry.avatar_awards_possible ||
          earned > entry.avatar_awards_earned) {
        entry.avatar_awards_possible = possible;
        entry.avatar_awards_earned = earned;
        entry.avatar_award_list.clear();
        for (const auto& view :
             profile->GetTitleAvatarAwardList(entry.title_id)) {
          ui::GameDashboard::AvatarAward award;
          std::copy(std::begin(view.asset_id), std::end(view.asset_id),
                    award.asset_id.begin());
          award.name = wxString(xe::to_utf8(view.name).c_str(), wxConvUTF8);
          award.text = wxString(
              xe::to_utf8(view.earned ? view.desc : view.locked_desc).c_str(),
              wxConvUTF8);
          if (view.unlock_time) {
            // FILETIME: 100 ns since 1601.
            const time_t t = time_t(view.unlock_time / 10000000ull -
                                    11644473600ull);
            award.date = wxDateTime(t).Format("%d/%m/%Y");
          }
          award.body = view.body;
          award.earned = view.earned;
          award.secret = view.secret;
          award.image = view.image;
          entry.avatar_award_list.push_back(std::move(award));
        }
      }
      auto stats = profile->GetTitleAchievementStats(entry.title_id);
      if (stats.achievements_total > entry.achievements_total) {
        entry.achievements_total = stats.achievements_total;
        entry.achievements_unlocked = stats.achievements_unlocked;
        entry.gamerscore_total = stats.gamerscore_total;
        entry.gamerscore_earned = stats.gamerscore_earned;
        entry.achievement_list.clear();
        for (const auto& view :
             profile->GetTitleAchievementList(entry.title_id)) {
          ui::GameDashboard::Achievement achievement;
          achievement.name =
              wxString(xe::to_utf8(view.name).c_str(), wxConvUTF8);
          achievement.text = wxString(
              xe::to_utf8(view.earned ? view.desc : view.locked_desc).c_str(),
              wxConvUTF8);
          if (achievement.text.empty()) {
            achievement.text =
                wxString(xe::to_utf8(view.desc).c_str(), wxConvUTF8);
          }
          if (view.unlock_time) {
            // FILETIME: 100 ns since 1601.
            const time_t t = time_t(view.unlock_time / 10000000ull -
                                    11644473600ull);
            achievement.date = wxDateTime(t).Format("%d/%m/%Y");
          }
          achievement.gamerscore = view.gamerscore;
          achievement.earned = view.earned;
          achievement.secret = view.secret;
          achievement.image = view.image;
          entry.achievement_list.push_back(std::move(achievement));
        }
      }
    }
  }
}

void GameListPanel::StartIconLoad() {
  ++icon_load_generation_;
  if (visible_indices_.empty()) {
    return;
  }
  int gen = icon_load_generation_;
  CallAfter([this, gen]() { ProcessIconChunk(0, gen); });
}

void GameListPanel::ProcessIconChunk(size_t start, int gen) {
  if (gen != icon_load_generation_) {
    return;
  }

  // Tune so each chunk stays well under one frame (~16ms): a PNG decode +
  // rescale is a few ms, so 8 per chunk keeps the UI responsive. Walk visible
  // rows so the cards on screen resolve first.
  constexpr size_t kChunkSize = 8;
  size_t end = std::min(start + kChunkSize, visible_indices_.size());
  for (size_t r = start; r < end; ++r) {
    auto& entry = entries_[visible_indices_[r]];
    if (!entry.card.IsOk()) {
      entry.card = MakeCard(entry);
      if (!entry.card.IsOk()) {
        continue;
      }
    }
    grid_->SetItemCard(r, entry.card);
  }
  if (end < visible_indices_.size()) {
    CallAfter([this, end, gen]() { ProcessIconChunk(end, gen); });
  }
}

wxBitmap GameListPanel::MakeCard(const Entry& entry) const {
  auto* library = emulator_window_ ? emulator_window_->game_library() : nullptr;
  if (!library) {
    return wxBitmap();
  }
  // Scale 1: the image list addresses device pixels directly.
  wxBitmapBundle art = ui::DecodePngIcon(
      xe::filesystem::ReadAllBytes(library->IconPath(entry.key())),
      icon_size_px_, 1.0);

  wxBitmap card(icon_size_px_, icon_size_px_, 32);
  wxMemoryDC dc(card);
  dc.SetBackground(wxBrush(wxColour(40, 40, 40)));
  dc.Clear();
  dc.DrawBitmap(art.IsOk() ? art.GetBitmap(wxSize(icon_size_px_, icon_size_px_))
                           : not_played_placeholder_,
                0, 0, true);

  const wxBitmap& ball =
      compat_balls_[static_cast<size_t>(GetEntryCompatState(entry))];
  const int inset = std::max(1, icon_size_px_ / 32);
  dc.DrawBitmap(ball, icon_size_px_ - ball.GetWidth() - inset,
                icon_size_px_ - ball.GetHeight() - inset, true);
  dc.SelectObject(wxNullBitmap);
  return card;
}

void GameListPanel::OnSearch(wxCommandEvent&) {
  filter_lower_ = ToLower(search_->GetValue().utf8_string());
  Repopulate();
}

void GameListPanel::LaunchOrPrompt(const LibraryKey& key,
                                   const std::filesystem::path& path) {
  if (!launch_cb_) {
    return;
  }
  std::error_code ec;
  if (!path.empty() && std::filesystem::exists(path, ec)) {
    MarkPlayed(key);
    launch_cb_(path);
    return;
  }
  wxString warning =
      path.empty()
          ? _("No file path is set for this title.\n\nBrowse for the file?")
          : wxString::Format(_("File not found:\n%s\n\nBrowse for the file?"),
                             wxString::FromUTF8(xe::path_to_utf8(path)));
  wxMessageDialog confirm(this, warning, _("Title not found"),
                          wxYES_NO | wxICON_WARNING);
  if (confirm.ShowModal() != wxID_YES) {
    return;
  }
  std::filesystem::path initial_dir =
      path.empty() ? std::filesystem::path() : path.parent_path();
  wxFileDialog dlg(this, _("Select Content Package"),
                   initial_dir.empty()
                       ? wxString()
                       : wxString::FromUTF8(xe::path_to_utf8(initial_dir)),
                   wxEmptyString,
                   _("Supported Files|*;*.iso;*.xex;*.zar|"
                     "Disc Image (*.iso)|*.iso|"
                     "Disc Archive (*.zar)|*.zar|"
                     "Xbox Executable (*.xex)|*.xex|"
                     "All Files (*.*)|*.*"),
                   wxFD_OPEN | wxFD_FILE_MUST_EXIST);
  if (dlg.ShowModal() == wxID_OK) {
    // Replacement chosen, drop the stale path.
    if (emulator_window_) {
      if (auto* library = emulator_window_->game_library()) {
        library->RemovePath(key, path);
      }
    }
    MarkPlayed(key);
    launch_cb_(std::filesystem::path(dlg.GetPath().utf8_string()));
  }
}

void GameListPanel::MarkPlayed(const LibraryKey& key) {
  auto* library = emulator_window_ ? emulator_window_->game_library() : nullptr;
  if (!library) {
    return;
  }
  const time_t now = std::time(nullptr);
  if (!library->MarkPlayed(key, now)) {
    return;
  }
  // Keep the row in step with what was just written, so a sort or the info
  // pane doesn't show a stale time until the next Reload().
  for (auto& entry : entries_) {
    if (entry.key() == key) {
      entry.last_run_time = now;
      break;
    }
  }
}

void GameListPanel::RefreshInfoPane() {
  if (!info_panel_) {
    return;
  }
  const Entry* entry = SelectedEntry();
  if (!entry) {
    // Keep the last id as a restore hint; a filter can hide the row without
    // the user having picked anything else.
    info_panel_->ShowNoSelection();
    ShowInfoPane(false);
    return;
  }
  ShowInfoPane(true);
  selected_key_ = entry->key();
  GameInfoPanel::TitleStats stats;
  stats.last_played = entry->last_run_time;
  stats.achievements_unlocked = entry->achievements_unlocked;
  stats.achievements_total = entry->achievements_total;
  stats.gamerscore_earned = entry->gamerscore_earned;
  stats.gamerscore_total = entry->gamerscore_total;
  info_panel_->ShowTitle(entry->key(), GetEntryCompatState(*entry), stats);
}

void GameListPanel::ShowInfoPane(bool show) {
  // The dashboard shows details on the back of the cover instead.
  show = show && !info_pane_closed_ && !dashboard_mode_;
  if (!splitter_ || !info_panel_ || show == splitter_->IsSplit()) {
    return;
  }
  if (!show) {
    splitter_->Unsplit(info_panel_);
    return;
  }
  // Sized from the width we have right now, never from one remembered while
  // the pane was folded away.
  const int width = GetClientSize().GetWidth();
  splitter_->SplitVertically(list_side_, info_panel_,
                             width - PaneWidthFor(width));
}

int GameListPanel::PaneWidthFor(int width) const {
  if (pane_fraction_ > 0.0) {
    return static_cast<int>(width * pane_fraction_ + 0.5);
  }
  // The right third, less a nudge that buys the grid one more column.
  return width - (width * 2 / 3 + FromDIP(10));
}

void GameListPanel::ApplySashPosition() {
  const int width = GetClientSize().GetWidth();
  if (!splitter_ || !splitter_->IsSplit() || width <= 0) {
    return;
  }
  splitter_->SetSashPosition(width - PaneWidthFor(width));
}

void GameListPanel::OnItemActivated(int index) {
  if (index < 0 || index >= static_cast<int>(visible_indices_.size())) {
    return;
  }
  size_t idx = visible_indices_[index];
  if (idx >= entries_.size()) {
    return;
  }
  LaunchOrPrompt(entries_[idx].key(), entries_[idx].path);
}

void GameListPanel::OnSelectionChanged(bool clicked) {
  info_pane_closed_ = false;
  // Opening the pane reflows the grid. After a click it waits out the double
  // click time so the second click lands on the same card.
  if (clicked && !splitter_->IsSplit()) {
    pane_open_timer_.StartOnce(wxSystemSettings::GetMetric(wxSYS_DCLICK_MSEC));
    return;
  }
  RefreshInfoPane();
}

CompatState GameListPanel::GetEntryCompatState(const Entry& e) const {
  CompatState base = GetCompatState(e.title_id);
  // Best of (achievements unlocked %) and (gamerscore earned %).
  float pct = 0.0f;
  if (e.achievements_total > 0) {
    pct = std::max(pct, static_cast<float>(e.achievements_unlocked) /
                            static_cast<float>(e.achievements_total));
  }
  if (e.gamerscore_total > 0) {
    pct = std::max(pct, static_cast<float>(e.gamerscore_earned) /
                            static_cast<float>(e.gamerscore_total));
  }
  if (pct >= 0.80f) {
    return CompatState::kPlayable;
  }
  if (base == CompatState::kUnknown && pct >= 0.10f) {
    return CompatState::kGameplay;
  }
  return base;
}

void GameListPanel::OnItemContextMenu(int index) {
  // On the dashboard, away from the cards: only the background.
  if (index < 0 || index >= static_cast<int>(visible_indices_.size()) ||
      visible_indices_[index] >= entries_.size()) {
    if (dashboard_mode_) {
      wxMenu menu;
      AppendBackgroundMenu(menu);
      ShowContextMenu(menu);
    }
    return;
  }
  size_t idx = visible_indices_[index];
  const Entry& entry = entries_[idx];

  // Everything else a title affords lives in the info pane; the menu keeps
  // only the two actions the pane has no place for.
  wxMenu menu;
  if (!entry.path.empty()) {
    if (entry.discs.size() > 1) {
      auto* launch_submenu = new wxMenu;
      size_t disc_num = 1;
      for (const auto& disc : entry.discs) {
        auto* item = launch_submenu->Append(
            wxID_ANY, wxString::Format(_("Disc %zu"), disc_num));
        menu.Bind(
            wxEVT_MENU,
            [this, key = entry.key(), path = disc.path](wxCommandEvent&) {
              LaunchOrPrompt(key, path);
            },
            item->GetId());
        ++disc_num;
      }
      menu.AppendSubMenu(launch_submenu, _("Launch"));
    } else {
      auto* launch = menu.Append(wxID_ANY, _("Launch"));
      menu.Bind(
          wxEVT_MENU,
          [this, key = entry.key(), path = entry.path](wxCommandEvent&) {
            LaunchOrPrompt(key, path);
          },
          launch->GetId());
    }
    menu.AppendSeparator();
  }

  bool has_download = false;
  if (dashboard_mode_ && dashboard_->CanDownloadCover(index, &has_download)) {
    auto* cover = menu.Append(wxID_ANY, has_download
                                            ? _("Download another cover")
                                            : _("Download cover"));
    menu.Bind(
        wxEVT_MENU,
        [this, index](wxCommandEvent&) {
          dashboard_->DownloadAnotherCover(index);
        },
        cover->GetId());
  }

  auto* remove = menu.Append(wxID_ANY, _("Remove from list"));
  menu.Bind(
      wxEVT_MENU,
      [this, key = entry.key(),
       display_name = entry.title_name](wxCommandEvent&) {
        wxString name = display_name.empty()
                            ? wxString::Format(_("title %08X"), key.title_id)
                            : wxString::FromUTF8(display_name);
        wxString message = wxString::Format(
            _("Remove %s from the list?\n\nThis only removes it from the "
              "list in Kixenia; game files on disk are kept."),
            name);
        int reply =
            wxMessageBox(message, _("Remove from list"),
                         wxYES_NO | wxICON_QUESTION, wxGetTopLevelParent(this));
        if (reply != wxYES) {
          return;
        }
        auto* library =
            emulator_window_ ? emulator_window_->game_library() : nullptr;
        if (!library) {
          return;
        }
        library->Remove(key);
        Reload();
      },
      remove->GetId());
  if (dashboard_mode_) {
    menu.AppendSeparator();
    AppendBackgroundMenu(menu);
  }
  ShowContextMenu(menu);
}

void GameListPanel::ShowContextMenu(wxMenu& menu) {
  // 2px upward offset puts the cursor in the menu's top padding so X11's
  // trailing right-release doesn't activate the first item.
  // TODO(has207): retest on wxWidgets update — drop if PopupMenu starts
  // anchoring via gtk_menu_popup_at_widget.
  wxPoint pos = ScreenToClient(wxGetMousePosition());
  pos.y -= 2;
  PopupMenu(&menu, pos);
}

std::filesystem::path GameListPanel::DashboardThemeDir() const {
  auto* emulator = emulator_window_ ? emulator_window_->emulator() : nullptr;
  if (!emulator) {
    return {};
  }
  return emulator->storage_root() / "kixenia" / "dashboard_theme";
}

void GameListPanel::AppendBackgroundMenu(wxMenu& menu) {
  namespace kutil = kernel::util;
  std::string current;
  const auto theme_dir = DashboardThemeDir();
  if (!theme_dir.empty()) {
    try {
      const auto t = toml::parse_file(
          xe::path_to_utf8(theme_dir / "theme.toml"));
      current = t["source"].value_or(std::string());
    } catch (const toml::parse_error&) {
    }
  }
  auto* sub = new wxMenu;
  auto add = [&](const wxString& label, const std::string& source,
                 std::function<void()> apply) {
    auto* item = sub->AppendRadioItem(wxID_ANY, label);
    item->Check(source == current);
    menu.Bind(
        wxEVT_MENU, [apply = std::move(apply)](wxCommandEvent&) { apply(); },
        item->GetId());
  };
  add(_("Default"), std::string(), [this]() {
    SetDashboardTheme(std::string(), std::string(), {});
  });
  add(_("Selected game's art"), "game-art", [this]() {
    SetDashboardTheme(std::string(), "game-art", {});
  });
  // The themes games ship, from the library's records.
  bool any = false;
  auto* library = emulator_window_ ? emulator_window_->game_library() : nullptr;
  if (library) {
    for (const auto& entry : library->entries()) {
      const auto record = kutil::LoadThemesRecord(ThemeRecordDir(entry.key()));
      if (!record) {
        continue;
      }
      for (size_t i = 0; i < record->size(); ++i) {
        const auto& theme = (*record)[i];
        if (theme.game_art) {
          continue;
        }
        const std::string source = fmt::format(
            "game:{:08X}:{:08X}:{}", entry.title_id, entry.version, i);
        if (!any) {
          sub->AppendSeparator();
          any = true;
        }
        add(wxString::FromUTF8(theme.name.empty() ? entry.name : theme.name),
            source, [this, theme, source]() {
              std::vector<std::vector<uint8_t>> wallpapers;
              for (const auto& file : theme.wallpapers) {
                std::ifstream in(file, std::ios::binary);
                wallpapers.emplace_back(std::istreambuf_iterator<char>(in),
                                        std::istreambuf_iterator<char>());
              }
              SetDashboardTheme(theme.name, source, wallpapers);
            });
      }
    }
  }
  // Themes installed in the content folder: <xuid>/<title>/00030000/<file>.
  auto* emulator = emulator_window_ ? emulator_window_->emulator() : nullptr;
  if (emulator) {
    bool separated = false;
    std::error_code ec;
    for (const auto& xuid :
         std::filesystem::directory_iterator(emulator->content_root(), ec)) {
      std::error_code ec2;
      for (const auto& title :
           std::filesystem::directory_iterator(xuid.path(), ec2)) {
        const auto themes_dir = title.path() / "00030000";
        std::error_code ec3;
        if (!std::filesystem::is_directory(themes_dir, ec3)) {
          continue;
        }
        for (const auto& file :
             std::filesystem::directory_iterator(themes_dir, ec3)) {
          if (!file.is_regular_file(ec3) ||
              !kutil::LooksLikeThemePackage(file.path())) {
            continue;
          }
          auto header =
              vfs::XContentContainerDevice::ReadContainerHeader(file.path());
          std::string name =
              header ? xe::to_utf8(header->content_metadata.display_name(
                           XLanguage::kEnglish))
                     : std::string();
          if (name.empty()) {
            name = xe::path_to_utf8(file.path().filename());
          }
          if (!separated) {
            sub->AppendSeparator();
            separated = true;
          }
          const std::string source =
              "installed:" + xe::path_to_utf8(file.path());
          add(wxString::FromUTF8(name), source,
              [this, path = file.path(), source]() {
                if (auto theme = kutil::ReadThemePackage(path)) {
                  SetDashboardTheme(theme->name, source, theme->wallpapers);
                }
              });
        }
      }
    }
  }
  menu.AppendSubMenu(sub, _("Dashboard background"));
}

void GameListPanel::SetDashboardTheme(
    const std::string& name, const std::string& source,
    const std::vector<std::vector<uint8_t>>& wallpapers) {
  const auto dir = DashboardThemeDir();
  if (dir.empty()) {
    return;
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  if (!wallpapers.empty() || !source.empty()) {
    std::filesystem::create_directories(dir, ec);
    for (size_t i = 0; i < wallpapers.size(); ++i) {
      std::ofstream out(dir / fmt::format("{}.jpg", i + 1),
                        std::ios::binary | std::ios::trunc);
      out.write(reinterpret_cast<const char*>(wallpapers[i].data()),
                wallpapers[i].size());
    }
    toml::table t;
    t.insert("name", name);
    t.insert("source", source);
    t.insert("count", int64_t(wallpapers.size()));
    std::ofstream out(dir / "theme.toml", std::ios::trunc);
    out << t;
  }
  LoadDashboardTheme();
}

void GameListPanel::LoadDashboardTheme() {
  std::vector<std::filesystem::path> files;
  bool game_art = false;
  const auto dir = DashboardThemeDir();
  if (!dir.empty()) {
    try {
      const auto t = toml::parse_file(xe::path_to_utf8(dir / "theme.toml"));
      game_art = t["source"].value_or(std::string()) == "game-art";
      const int64_t count = t["count"].value_or(int64_t(0));
      for (int64_t i = 1; i <= count && i <= 16; ++i) {
        files.push_back(dir / fmt::format("{}.jpg", i));
      }
    } catch (const toml::parse_error&) {
    }
  }
  dashboard_->SetWallpapers(files);
  dashboard_->SetFollowGameArt(game_art);
}

const GameListPanel::Entry* GameListPanel::SelectedEntry() const {
  if (!grid_) {
    return nullptr;
  }
  const int row = grid_->GetSelection();
  if (row < 0 || row >= static_cast<int>(visible_indices_.size())) {
    return nullptr;
  }
  size_t idx = visible_indices_[row];
  if (idx >= entries_.size()) {
    return nullptr;
  }
  return &entries_[idx];
}

std::filesystem::path GameListPanel::GetSelectedPath() const {
  const Entry* e = SelectedEntry();
  return e ? e->path : std::filesystem::path{};
}

void GameListPanel::MoveSelection(Direction direction) {
  if (!grid_ || visible_indices_.empty()) {
    return;
  }
  if (dashboard_mode_) {
    dashboard_->SetFocus();
    switch (direction) {
      case Direction::kLeft:
        dashboard_->Navigate(-1);
        break;
      case Direction::kRight:
        dashboard_->Navigate(1);
        break;
      case Direction::kUp:
        if (!dashboard_->ScrollDetails(-2)) {
          dashboard_->SetFlipped(true);
        }
        break;
      case Direction::kDown:
        // Reads down the back of a turned card; past that, turns it back.
        if (!dashboard_->ScrollDetails(2)) {
          dashboard_->SetFlipped(false);
        }
        break;
    }
    return;
  }
  // The grid reports the change back, which refreshes the pane and callback.
  grid_->SetFocus();
  grid_->MoveSelection(direction);
}

void GameListPanel::ActivateSelected() {
  if (dashboard_mode_ && dashboard_->IsShown()) {
    // Launch what is in front of the player, by the dashboard's own index.
    OnItemActivated(dashboard_->GetSelection());
    return;
  }
  const Entry* e = SelectedEntry();
  if (e && !e->path.empty()) {
    LaunchOrPrompt(e->key(), e->path);
  }
}

void GameListPanel::FocusSearch() {
  if (search_) {
    search_->SetFocus();
  }
}

void GameListPanel::FlipSelected() {
  if (dashboard_mode_) {
    dashboard_->ToggleFlip();
  }
}

void GameListPanel::TurnBack() {
  if (dashboard_mode_) {
    dashboard_->SetFlipped(false);
  }
}

void GameListPanel::TurnAvatar(double rate) {
  if (dashboard_) {
    dashboard_->SetAvatarTurn(rate);
  }
}

void GameListPanel::JumpSelection(int pages) {
  if (dashboard_mode_ && !visible_indices_.empty()) {
    dashboard_->SetFocus();
    // As many as the carousel shows to one side.
    dashboard_->MoveSelection(pages * 5);
  }
}

void GameListPanel::CycleCategory(int delta) {
  if (categories_.size() < 2) {
    return;
  }
  size_t current = 0;
  for (size_t i = 0; i < categories_.size(); ++i) {
    if (categories_[i].key == category_key_) {
      current = i;
      break;
    }
  }
  const int count = int(categories_.size());
  SelectCategory(size_t(((int(current) + delta) % count + count) % count));
}

std::filesystem::path GameListPanel::CatalogDir() const {
  auto* emulator = emulator_window_ ? emulator_window_->emulator() : nullptr;
  return emulator ? emulator->storage_root() / "kixenia" / "catalog"
                  : std::filesystem::path();
}

const ui::CatalogInfo* GameListPanel::CatalogFor(uint32_t title_id) {
  auto it = catalog_.find(title_id);
  if (it == catalog_.end()) {
    it = catalog_.emplace(title_id, ui::LoadCatalogInfo(CatalogDir(), title_id))
             .first;
  }
  return it->second ? &*it->second : nullptr;
}

std::vector<std::string> GameListPanel::EntryCategories(const Entry& entry) {
  std::vector<std::string> keys = {"all"};
  // Collections the library and the profile make on their own.
  constexpr time_t kRecent = 30 * 24 * 60 * 60;
  if (entry.last_run_time > 0 &&
      std::time(nullptr) - entry.last_run_time < kRecent) {
    keys.push_back("recent");
  }
  if (entry.last_run_time == 0) {
    keys.push_back("unplayed");
  }
  if (entry.achievements_total > 0 &&
      entry.achievements_unlocked < entry.achievements_total) {
    keys.push_back("pending");
  }
  const CompatState state = GetEntryCompatState(entry);
  if (state == CompatState::kPlayable || state == CompatState::kGameplay) {
    keys.push_back("playable");
  }
  // What the marketplace says: genres (Kinect and Homebrew among them),
  // the decade and the publisher.
  const ui::CatalogInfo* info = CatalogFor(entry.title_id);
  if (info && !info->genres.empty()) {
    for (const auto& genre : info->genres) {
      keys.push_back("genre:" + genre);
    }
  } else {
    keys.push_back("genre:");
  }
  if (info && info->year.size() == 4) {
    keys.push_back("decade:" + info->year.substr(0, 3) + "0");
  }
  if (info && !info->publisher.empty()) {
    keys.push_back("publisher:" + info->publisher);
  }
  return keys;
}

void GameListPanel::RebuildCategories() {
  std::map<std::string, size_t> counts;
  for (const auto& entry : entries_) {
    for (const auto& key : EntryCategories(entry)) {
      ++counts[key];
    }
  }
  std::vector<Category> list;
  auto add = [&](const std::string& key, const wxString& label) {
    const auto it = counts.find(key);
    const size_t count = it == counts.end() ? 0 : it->second;
    if (count || key == "all") {
      list.push_back({key, label, count});
    }
  };
  // Prefixed keys with their count, most games first.
  auto by_prefix = [&](const std::string& prefix, size_t at_least) {
    std::vector<std::pair<size_t, std::string>> found;
    for (const auto& [key, count] : counts) {
      if (key.size() > prefix.size() && key.compare(0, prefix.size(), prefix) == 0 &&
          count >= at_least) {
        found.emplace_back(count, key.substr(prefix.size()));
      }
    }
    std::stable_sort(found.begin(), found.end(),
                     [](const auto& a, const auto& b) { return a.first > b.first; });
    return found;
  };
  add("all", _("All"));
  add("recent", _("Recent"));
  add("unplayed", _("Never played"));
  add("pending", _("Achievements to unlock"));
  add("playable", _("Playable titles"));
  for (const auto& [count, genre] : by_prefix("genre:", 1)) {
    add("genre:" + genre, wxString::FromUTF8(ui::ShortGenre(genre)));
  }
  add("genre:", _("No category"));
  {
    auto decades = by_prefix("decade:", 1);
    std::sort(decades.begin(), decades.end(),
              [](const auto& a, const auto& b) { return a.second < b.second; });
    for (const auto& [count, decade] : decades) {
      add("decade:" + decade,
          wxString::Format(_("Years %s"), wxString::FromUTF8(decade)));
    }
  }
  // Only publishers with a few games: one tab per game says nothing.
  for (const auto& [count, publisher] : by_prefix("publisher:", 3)) {
    add("publisher:" + publisher,
        wxString::Format(_("Publisher: %s"), wxString::FromUTF8(publisher)));
  }

  // A key that is gone (its last game left it) falls back to everything.
  const bool members_may_change = category_key_ != "all";
  size_t selected = 0;
  bool found = false;
  for (size_t i = 0; i < list.size(); ++i) {
    if (list[i].key == category_key_) {
      selected = i;
      found = true;
      break;
    }
  }
  if (!found) {
    category_key_ = "all";
  }
  categories_ = std::move(list);

  std::vector<wxString> labels;
  category_choice_->Freeze();
  category_choice_->Clear();
  for (const auto& category : categories_) {
    labels.push_back(category.label);
    category_choice_->Append(
        wxString::Format("%s (%zu)", category.label, category.count));
  }
  category_choice_->SetSelection(int(selected));
  category_choice_->Thaw();
  dashboard_->SetCategories(labels, int(selected));
  if (members_may_change && loaded_) {
    Repopulate();
  }
}

void GameListPanel::SelectCategory(size_t index) {
  if (index >= categories_.size()) {
    return;
  }
  if (categories_[index].key == category_key_) {
    return;
  }
  category_key_ = categories_[index].key;
  category_choice_->SetSelection(int(index));
  std::vector<wxString> labels;
  for (const auto& category : categories_) {
    labels.push_back(category.label);
  }
  dashboard_->SetCategories(labels, int(index));
  Repopulate();
}

void GameListPanel::SetDashboardMode(bool dashboard) {
  dashboard_mode_ = dashboard;
  view_button_->SetLabel(dashboard ? _("Grid") : _("Dashboard"));
  if (dashboard) {
    ShowInfoPane(false);
    dashboard_->SetSelection(std::max(0, grid_->GetSelection()),
                             /*notify=*/true);
  } else {
    RefreshInfoPane();
  }
  ShowActiveView();
}

void GameListPanel::ShowActiveView() {
  if (!loaded_) {
    return;
  }
  loading_panel_->Hide();
  grid_->Show(!dashboard_mode_);
  dashboard_->Show(dashboard_mode_);
  list_side_->Layout();
  if (dashboard_mode_ && IsShownOnScreen()) {
    dashboard_->SetFocus();
  }
}

void GameListPanel::PopulateDashboard() {
  if (auto* emulator =
          emulator_window_ ? emulator_window_->emulator() : nullptr) {
    dashboard_->SetCoverDownloads(
        emulator->storage_root() / "kixenia" / "covers",
        cvars::dashboard_download_covers,
        emulator->storage_root() / "kixenia" / "catalog");
  }
  std::vector<ui::GameDashboard::Item> items;
  items.reserve(visible_indices_.size());
  auto* library = emulator_window_ ? emulator_window_->game_library() : nullptr;
  for (size_t idx : visible_indices_) {
    const auto& e = entries_[idx];
    ui::GameDashboard::Item item;
    item.title = e.title_name.empty() ? _("File Corrupted")
                                      : wxString::FromUTF8(e.title_name);
    item.title_id = e.title_id;
    item.version = e.version;
    item.version_text = wxString::FromUTF8(VersionToString(e.version));
    item.path = e.path;
    item.disc_count = e.discs.size();
    const CompatState state = GetEntryCompatState(e);
    item.compat_label = CompatStateName(state);
    item.compat_colour = CompatColor(state);
    item.compat_known = state != CompatState::kUnknown;
    if (e.last_run_time > 0) {
      item.last_played =
          wxDateTime(e.last_run_time).Format("%d/%m/%Y %H:%M");
    }
    if (e.achievements_total > 0) {
      item.achievements =
          wxString::Format(wxString::FromUTF8("%u / %u  \xc2\xb7  %u / %u G"),
                       e.achievements_unlocked,
                           e.achievements_total, e.gamerscore_earned,
                           e.gamerscore_total);
    }
    item.achievement_list = e.achievement_list;
    if (e.avatar_awards_possible > 0) {
      item.avatar_awards = wxString::Format(
          "%u / %u", e.avatar_awards_earned, e.avatar_awards_possible);
      item.avatar_award_list = e.avatar_award_list;
    }
    if (library) {
      item.icon_path = library->IconPath(e.key());
      item.award_record_dir = AwardRecordDir(e.key());
      item.background_art = GameArtPath(e.key());
    }
    items.push_back(std::move(item));
  }
  dashboard_->SetEmptyText(
      entries_.empty() || filter_lower_.empty()
          ? _("No games yet. Use File > Open or scan a folder to add some.")
          : wxString::Format(_("No games match \"%s\"."),
                             search_->GetValue()));
  dashboard_->SetItems(std::move(items));
  if (visible_indices_.empty()) {
    return;
  }
  const int selected = grid_->GetSelection();
  if (selected < 0) {
    // The dashboard always has a card in front; make the grid agree so that
    // A launches what is shown.
    grid_->SetSelection(0, /*notify=*/false);
  }
  dashboard_->SetSelection(std::max(0, selected), /*notify=*/false);
}

void GameListPanel::RefreshPlayer() {
  player_xuid_ = 0;
  player_name_.clear();
  if (emulator_window_ && emulator_window_->emulator()) {
    auto* kernel_state = emulator_window_->emulator()->kernel_state();
    auto* xam_state = kernel_state ? kernel_state->xam_state() : nullptr;
    auto* profiles = xam_state ? xam_state->profile_manager() : nullptr;
    if (auto* profile = profiles ? profiles->GetProfile(uint8_t(0)) : nullptr) {
      player_xuid_ = profile->xuid();
      player_name_ = wxString::FromUTF8(profile->name());
    }
  }
  avatar_ = ui::LoadAvatarStyle(AvatarPath());
  dashboard_->SetPlayer(player_name_, avatar_);
}

void GameListPanel::RefreshConsoleAvatar() {
  namespace avatar = kernel::xam::avatar;
  auto* emulator = emulator_window_ ? emulator_window_->emulator() : nullptr;
  auto* kernel_state = emulator ? emulator->kernel_state() : nullptr;
  auto* xam_state = kernel_state ? kernel_state->xam_state() : nullptr;
  // The avatar is built in guest memory; leave it alone while a title runs.
  if (!xam_state || emulator->is_title_open()) {
    return;
  }
  std::vector<uint8_t> manifest;
  uint64_t xuid = 0;
  if (auto* profiles = xam_state->profile_manager()) {
    if (auto* profile = profiles->GetProfile(uint8_t(0))) {
      manifest = profile->GetAvatarManifest();
      xuid = profile->xuid();
    }
  }
  if (manifest.size() < avatar::kManifestSize) {
    // A profile without an avatar gets one when a title asks for it (a
    // random one, kept in the profile). Until then show a random one, kept
    // for this session and this profile, without writing the profile.
    if (console_manifest_.size() == avatar::kManifestSize &&
        console_manifest_xuid_ == xuid) {
      manifest = console_manifest_;
    } else {
      manifest.assign(avatar::kManifestSize, 0);
      if (!avatar::RandomManifests(manifest.data(), 1, 3)) {
        return;
      }
    }
  }
  manifest.resize(avatar::kManifestSize);
  if (manifest == console_manifest_ && xuid == console_manifest_xuid_) {
    return;
  }

  avatar::HostAvatar host;
  if (!avatar::BuildHostAvatar(manifest.data(), &host,
                               FindAvatarAssetPack())) {
    XELOGW("Dashboard: no console avatar (no AvatarAssetPack found)");
    console_manifest_.clear();
    award_previews_.clear();
    dashboard_->SetConsoleAvatar(nullptr);
    return;
  }
  console_manifest_ = manifest;
  console_manifest_xuid_ = xuid;
  award_previews_.clear();
  dashboard_->SetConsoleAvatar(ui::PrepareConsoleAvatar(host));
}

bool GameListPanel::IsAvatarItemInstalled(
    const std::array<uint8_t, 16>& asset_id) const {
  auto* emulator = emulator_window_ ? emulator_window_->emulator() : nullptr;
  auto* kernel_state = emulator ? emulator->kernel_state() : nullptr;
  auto* content = kernel_state ? kernel_state->content_manager() : nullptr;
  if (!content) {
    return false;
  }
  // Avatar items (0x9000) are found by the asset id their header names; the
  // title id is the id's last four bytes.
  const uint32_t title_id = xe::load_and_swap<uint32_t>(&asset_id[12]);
  for (const auto& data : content->ListContent(0, 0, title_id,
                                               XContentType::kAvatarItem)) {
    std::filesystem::path path;
    uint8_t id[16];
    if (content->GetPackageHostPath(0, data, &path) &&
        vfs::ReadAvatarItemAssetId(path, id) &&
        std::memcmp(id, asset_id.data(), 16) == 0) {
      return true;
    }
  }
  return false;
}

GameListPanel::~GameListPanel() {
  award_recorder_stop_ = true;
  if (award_recorder_.joinable()) {
    award_recorder_.join();
  }
}

std::filesystem::path GameListPanel::GameArtPath(const LibraryKey& key) const {
  if (auto record = kernel::util::LoadThemesRecord(ThemeRecordDir(key))) {
    for (const auto& theme : *record) {
      if (theme.game_art && !theme.wallpapers.empty()) {
        return theme.wallpapers.front();
      }
    }
  }
  return {};
}

std::filesystem::path GameListPanel::ThemeRecordDir(
    const LibraryKey& key) const {
  auto* library = emulator_window_ ? emulator_window_->game_library() : nullptr;
  if (!library) {
    return {};
  }
  return library->IconPath(key).parent_path() / "themes";
}

std::filesystem::path GameListPanel::AwardRecordDir(
    const LibraryKey& key) const {
  auto* library = emulator_window_ ? emulator_window_->game_library() : nullptr;
  if (!library) {
    return {};
  }
  return library->IconPath(key).parent_path() / "avatar_awards";
}

void GameListPanel::RecordMissingAvatarAwards() {
  auto* library = emulator_window_ ? emulator_window_->game_library() : nullptr;
  if (!library) {
    return;
  }
  if (award_recorder_busy_) {
    award_recorder_again_ = true;
    return;
  }
  if (award_recorder_.joinable()) {
    award_recorder_.join();
  }
  struct Job {
    LibraryKey key;
    std::filesystem::path game;
    std::filesystem::path record;  // empty when the awards are recorded
    std::filesystem::path themes;  // empty when the themes are recorded
  };
  std::vector<Job> jobs;
  std::error_code ec;
  for (const auto& entry : library->entries()) {
    if (entry.paths.empty()) {
      continue;
    }
    auto record = AwardRecordDir(entry.key());
    auto themes = ThemeRecordDir(entry.key());
    if (std::filesystem::is_regular_file(record / "index.toml", ec)) {
      record.clear();
    }
    if (std::filesystem::is_regular_file(themes / "index.toml", ec)) {
      themes.clear();
    }
    if (!record.empty() || !themes.empty()) {
      jobs.push_back({entry.key(), entry.default_path().path, record, themes});
    }
  }
  if (jobs.empty()) {
    return;
  }
  XELOGI("Dashboard: recording the avatar awards and themes of {} games",
         jobs.size());
  award_recorder_busy_ = true;
  award_recorder_ = std::thread([this, jobs = std::move(jobs)]() {
    for (const auto& job : jobs) {
      if (award_recorder_stop_) {
        break;
      }
      std::error_code ec;
      // A game that isn't there now (an unplugged drive) is left for later.
      if (!std::filesystem::exists(job.game, ec)) {
        continue;
      }
      if (!job.themes.empty()) {
        const auto themes = kernel::util::LoadThemesOfGame(job.game);
        if (!kernel::util::SaveThemesRecord(job.themes, themes)) {
          XELOGW("Dashboard: can't record the themes of {:08X}",
                 job.key.title_id);
        } else if (!themes.empty()) {
          XELOGI("Dashboard: {:08X} ships {} dashboard themes or art",
                 job.key.title_id, themes.size());
          const LibraryKey key = job.key;
          CallAfter([this, key]() {
            dashboard_->SetBackgroundArt(key.title_id, key.version,
                                         GameArtPath(key));
          });
        }
      }
      if (job.record.empty()) {
        continue;
      }
      const auto awards = kernel::util::LoadAvatarAwardsOfGame(job.game);
      if (!kernel::util::SaveAvatarAwardsRecord(job.record, awards)) {
        XELOGW("Dashboard: can't record the avatar awards of {:08X}",
               job.key.title_id);
        continue;
      }
      if (!awards.empty()) {
        XELOGI("Dashboard: {:08X} ships {} avatar awards", job.key.title_id,
               awards.size());
        const LibraryKey key = job.key;
        CallAfter([this, key]() {
          // Previews built before the record had no award to put on.
          award_previews_.clear();
          dashboard_->AvatarAwardsRecorded(key.title_id, key.version);
        });
      }
    }
    CallAfter([this]() {
      award_recorder_busy_ = false;
      if (award_recorder_again_) {
        award_recorder_again_ = false;
        RecordMissingAvatarAwards();
      }
    });
  });
}

std::filesystem::path GameListPanel::FindAvatarAssetPack() const {
  // The system's asset pack ships with Kinect titles (and avatar
  // titles); take the first one next to a game in the library.
  if (auto* library = emulator_window_->game_library()) {
    std::error_code ec;
    for (const auto& game : library->entries()) {
      for (const auto& path : game.paths) {
        const auto candidate = path.path.parent_path() / "AvatarAssetPack";
        if (std::filesystem::is_regular_file(candidate, ec)) {
          return candidate;
        }
      }
    }
  }
  return {};
}

void GameListPanel::WearAvatarAward(
    const ui::GameDashboard::AvatarAward& award) {
  auto* emulator = emulator_window_ ? emulator_window_->emulator() : nullptr;
  auto* kernel_state = emulator ? emulator->kernel_state() : nullptr;
  auto* xam_state = kernel_state ? kernel_state->xam_state() : nullptr;
  if (!xam_state || emulator->is_title_open()) {
    return;
  }
  auto* profiles = xam_state->profile_manager();
  auto* profile = profiles ? profiles->GetProfile(uint8_t(0)) : nullptr;
  if (!profile) {
    wxMessageBox(_("Sign in to a profile to wear avatar awards."),
                 _("Avatar award"), wxOK | wxICON_INFORMATION, this);
    return;
  }
  bool changed = false;
  const uint32_t result = xam_state->user_tracker()->WearAvatarAsset(
      profile->xuid(), award.asset_id.data(), &changed);
  if (result == X_HRESULT(kernel::util::avatar_award::kManifestSizeError)) {
    // The profile has no avatar of its own yet (the one shown is a stand-in
    // until a title asks for it).
    wxMessageBox(_("This profile has no avatar yet. Make one in the Avatar "
                   "Editor first."),
                 _("Avatar award"), wxOK | wxICON_INFORMATION, this);
    return;
  }
  if (XSUCCEEDED(result) && !changed) {
    // The xam leaves the manifest as it is for an asset of the other body.
    wxMessageBox(_("This award is made for the other body type."),
                 _("Avatar award"), wxOK | wxICON_INFORMATION, this);
    return;
  }
  if (XFAILED(result)) {
    XELOGW("Dashboard: wearing award asset {:02X}{:02X}... failed ({:08X})",
           award.asset_id[0], award.asset_id[1], result);
    wxMessageBox(_("The avatar can't wear this award."), _("Avatar award"),
                 wxOK | wxICON_WARNING, this);
    return;
  }
  // The profile's avatar changed: build it again, and the previews with it.
  award_previews_.clear();
  RefreshConsoleAvatar();
}

std::shared_ptr<const ui::ConsoleAvatarModel> GameListPanel::PreviewAvatarAward(
    const ui::GameDashboard::AvatarAward& award,
    const std::vector<uint8_t>& strb, bool* stand_in) {
  namespace avatar = kernel::xam::avatar;
  *stand_in = false;
  auto* emulator = emulator_window_ ? emulator_window_->emulator() : nullptr;
  // Built in guest memory, like the avatar itself.
  if (!emulator || emulator->is_title_open() ||
      console_manifest_.size() != avatar::kManifestSize) {
    return nullptr;
  }
  if (auto found = award_previews_.find(award.asset_id);
      found != award_previews_.end()) {
    *stand_in = found->second.second;
    return found->second.first;
  }
  // The asset id's byte 7 holds the bodies it's made for. An award for the
  // other body is tried on by an avatar of that body.
  std::vector<uint8_t> manifest = console_manifest_;
  const uint32_t bodies = award.asset_id[7] & 0x3;
  bool other = false;
  if (bodies && !(avatar::ManifestBodyType(manifest.data()) & bodies)) {
    const uint32_t body = (bodies & 1) ? 1 : 2;
    auto& stand_in_manifest = stand_in_manifests_[body];
    if (stand_in_manifest.size() != avatar::kManifestSize) {
      stand_in_manifest.assign(avatar::kManifestSize, 0);
      if (!avatar::RandomManifests(stand_in_manifest.data(), 1, body)) {
        stand_in_manifest.clear();
        return nullptr;
      }
    }
    manifest = stand_in_manifest;
    other = true;
  }
  bool changed = false;
  std::shared_ptr<const ui::ConsoleAvatarModel> model;
  if (XSUCCEEDED(avatar::WearPart(manifest.data(), award.asset_id.data(),
                                  &changed)) &&
      changed) {
    avatar::HostAssetMap assets;
    if (!strb.empty()) {
      assets.emplace(award.asset_id, strb);
    }
    avatar::HostAvatar host;
    const auto start = std::chrono::steady_clock::now();
    if (avatar::BuildHostAvatar(manifest.data(), &host, FindAvatarAssetPack(),
                                &assets)) {
      model = ui::PrepareConsoleAvatar(host);
    }
    XELOGI("Dashboard: award preview built in {} ms",
           std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - start)
               .count());
  } else {
    XELOGW("Dashboard: the avatar can't wear award asset {:02X}{:02X}...",
           award.asset_id[0], award.asset_id[1]);
  }
  award_previews_[award.asset_id] = {model, other};
  *stand_in = other;
  return model;
}

std::filesystem::path GameListPanel::AvatarPath() const {
  if (!emulator_window_ || !emulator_window_->emulator()) {
    return {};
  }
  return ui::AvatarStylePath(emulator_window_->emulator()->storage_root(),
                             player_xuid_);
}

void GameListPanel::OpenAvatarEditor() {
  // The pad's X arrives again while the editor is up.
  static bool open = false;
  if (open) {
    return;
  }
  open = true;
  struct Reset {
    bool& flag;
    ~Reset() { flag = false; }
  } reset{open};
  if (dashboard_->HasConsoleAvatar()) {
    OpenConsoleAvatarEditor();
    return;
  }
  RefreshPlayer();
  ui::AvatarEditorDialog dialog(wxGetTopLevelParent(this), player_name_,
                                avatar_);
  if (dialog.ShowModal() != wxID_OK) {
    return;
  }
  avatar_ = dialog.style();
  const auto path = AvatarPath();
  if (path.empty() || !ui::SaveAvatarStyle(path, avatar_)) {
    wxMessageBox(_("Could not save the avatar."), _("Avatar"),
                 wxOK | wxICON_WARNING, wxGetTopLevelParent(this));
  }
  dashboard_->SetPlayer(player_name_, avatar_);
}
void GameListPanel::OpenConsoleAvatarEditor() {
  namespace avatar = kernel::xam::avatar;
  auto* emulator = emulator_window_ ? emulator_window_->emulator() : nullptr;
  auto* kernel_state = emulator ? emulator->kernel_state() : nullptr;
  auto* xam_state = kernel_state ? kernel_state->xam_state() : nullptr;
  wxWindow* top = wxGetTopLevelParent(this);
  // The avatar is built in guest memory, which a running title owns.
  if (!xam_state || emulator->is_title_open()) {
    return;
  }
  auto* profiles = xam_state->profile_manager();
  auto* profile = profiles ? profiles->GetProfile(uint8_t(0)) : nullptr;
  if (!profile) {
    wxMessageBox(_("Sign in to a profile to edit its avatar."), _("Avatar"),
                 wxOK | wxICON_INFORMATION, top);
    return;
  }
  // A profile without an avatar of its own starts from the one shown, and
  // saving makes it the profile's.
  std::vector<uint8_t> manifest = profile->GetAvatarManifest();
  if (manifest.size() != avatar::kManifestSize &&
      console_manifest_xuid_ == profile->xuid()) {
    manifest = console_manifest_;
  }
  if (manifest.size() != avatar::kManifestSize) {
    return;
  }
  const uint64_t xuid = profile->xuid();
  // The editor reads the first controller itself: the pad thread leaves a
  // window under a modal dialog alone.
  auto poll_pad = [emulator](ui::AvatarEditorPad* pad) {
    auto* input = emulator->input_system();
    if (!input) {
      return false;
    }
    auto lock = input->lock();
    for (uint32_t user = 0; user < XUserMaxUserCount; ++user) {
      hid::X_INPUT_STATE state;
      // The UI's read: no input blockers, nothing marked consumed.
      if (input->GetStateForUI(user, hid::X_INPUT_FLAG::X_INPUT_FLAG_GAMEPAD,
                               &state) == X_ERROR_SUCCESS) {
        pad->buttons = state.gamepad.buttons;
        pad->left_trigger = state.gamepad.left_trigger;
        pad->right_trigger = state.gamepad.right_trigger;
        pad->thumb_lx = state.gamepad.thumb_lx;
        pad->thumb_ly = state.gamepad.thumb_ly;
        return true;
      }
    }
    return false;
  };
  // Every avatar award the profile's games define: the editor lists the
  // earned ones whose item is installed, and takes the others off.
  std::vector<ui::AvatarEditorAward> awards;
  // The items installed for a title, read once: by the title in the asset
  // id, where the avatar is drawn from (FindInstalledAsset).
  using AssetIds = std::set<std::array<uint8_t, 16>>;
  std::map<uint32_t, AssetIds> installed_items;
  auto installed = [&](const std::array<uint8_t, 16>& asset_id) {
    const uint32_t asset_title =
        kernel::util::avatar_award::AssetTitleId(asset_id.data());
    auto found = installed_items.find(asset_title);
    if (found == installed_items.end()) {
      found = installed_items.emplace(asset_title, AssetIds()).first;
      if (auto* content = kernel_state->content_manager()) {
        for (const auto& data : content->ListContent(
                 0, 0, asset_title, XContentType::kAvatarItem)) {
          std::filesystem::path path;
          std::array<uint8_t, 16> id;
          if (content->GetPackageHostPath(0, data, &path) &&
              vfs::ReadAvatarItemAssetId(path, id.data())) {
            found->second.insert(id);
          }
        }
      }
    }
    return found->second.count(asset_id) != 0;
  };
  if (profile->dashboard_gpd().IsValid()) {
    const auto& dashboard = profile->dashboard_gpd();
    for (const auto* info : dashboard.GetTitlesInfo()) {
      const uint32_t title_id = info->title_id;
      const auto list = profile->GetTitleAvatarAwardList(title_id);
      if (list.empty()) {
        continue;
      }
      const wxString game = wxString::FromUTF8(
          xe::to_utf8(dashboard.GetTitleName(title_id)).c_str());
      for (const auto& view : list) {
        ui::AvatarEditorAward award;
        std::copy(std::begin(view.asset_id), std::end(view.asset_id),
                  award.asset_id.begin());
        award.name = wxString::FromUTF8(xe::to_utf8(view.name).c_str());
        award.game = game;
        award.earned = view.earned;
        // Only an earned award's item is looked for.
        award.installed = award.earned && installed(award.asset_id);
        awards.push_back(std::move(award));
      }
    }
  }
  // The profile's outfits, kept as the console's editor keeps them: saved
  // games of AvatarEditor.xex, which sees the same ones.
  ui::AvatarEditorOutfits outfits;
  if (auto* content = kernel_state->content_manager()) {
    namespace avatar_outfits = kernel::xam::avatar_outfits;
    auto listed = std::make_shared<std::vector<avatar_outfits::Outfit>>();
    outfits.list = [content, xuid, listed]() {
      *listed = avatar_outfits::List(content, xuid);
      std::vector<ui::AvatarEditorOutfit> result;
      for (const auto& outfit : *listed) {
        result.push_back(
            {wxString::FromUTF8(xe::to_utf8(outfit.name).c_str()),
             outfit.manifest});
      }
      return result;
    };
    outfits.save = [content, xuid](const wxString& name,
                                   const std::vector<uint8_t>& manifest) {
      return avatar_outfits::Save(content, xuid,
                                  xe::to_utf16(name.utf8_string()), manifest);
    };
    outfits.remove = [content, xuid, listed](size_t index) {
      return index < listed->size() &&
             avatar_outfits::Delete(content, xuid, (*listed)[index].data);
    };
  }
  ui::ConsoleAvatarEditorDialog dialog(
      top, wxString::FromUTF8(profile->name()), manifest,
      FindAvatarAssetPack(), profile->GetLanguage(), std::move(awards),
      poll_pad, std::move(outfits));
  if (dialog.ShowModal() != wxID_OK) {
    return;
  }
  // The profile may have signed out while the editor was up.
  auto* saved = xam_state->GetUserProfile(xuid);
  if (!saved || !xam_state->user_tracker()->SetAvatarManifest(
                    xuid, dialog.manifest())) {
    wxMessageBox(_("Could not save the avatar."), _("Avatar"),
                 wxOK | wxICON_WARNING, top);
    return;
  }
  // Show what the editor built rather than building it again; the manifest
  // as saved (with the wearer stamped), so a refresh sees no change.
  console_manifest_ = saved->GetAvatarManifest();
  console_manifest_xuid_ = xuid;
  award_previews_.clear();
  if (auto model = dialog.model()) {
    dashboard_->SetConsoleAvatar(model);
  } else {
    console_manifest_.clear();
    RefreshConsoleAvatar();
  }
}

void GameListPanel::SortEntries() {
  auto cmp = [this](const Entry& a, const Entry& b) -> bool {
    auto less_then = [this](bool a_lt_b) {
      return sort_descending_ ? !a_lt_b : a_lt_b;
    };
    // Every key tiebreaks by title. Two releases of a game share a name until
    // one is renamed, and equal names have to compare equivalent both ways or
    // the inversion makes each less than the other, which is not a strict
    // weak ordering.
    auto by_title = [&]() {
      const int c = xe::CompareTitles(a.title_name, b.title_name);
      return c == 0 ? false : less_then(c < 0);
    };
    switch (sort_key_) {
      case SortKey::kStatus: {
        // Ascending puts the best (Playable) first.
        auto sa = static_cast<uint8_t>(GetEntryCompatState(a));
        auto sb = static_cast<uint8_t>(GetEntryCompatState(b));
        return sa != sb ? less_then(sa > sb) : by_title();
      }
      case SortKey::kLastPlayed:
        return a.last_run_time != b.last_run_time
                   ? less_then(a.last_run_time < b.last_run_time)
                   : by_title();
      case SortKey::kTitle:
      default:
        return by_title();
    }
  };
  std::stable_sort(entries_.begin(), entries_.end(), cmp);
}

void GameListPanel::OnSortChanged() {
  sort_dir_button_->SetLabel(SortArrow(sort_descending_));
  const std::string sort_name = sort_key_ == SortKey::kLastPlayed
                                    ? "last_played"
                                : sort_key_ == SortKey::kStatus ? "status"
                                                                : "title";
  OVERRIDE_PERSIST_string(library_sort, sort_name);
  OVERRIDE_PERSIST_bool(library_sort_descending, sort_descending_);
  config::SaveConfig();
  Repopulate();
}

void GameListPanel::Repopulate() {
  SortEntries();
  visible_indices_.clear();
  visible_indices_.reserve(entries_.size());

  for (size_t i = 0; i < entries_.size(); ++i) {
    const auto& e = entries_[i];
    if (!filter_lower_.empty()) {
      std::string title_lower = ToLower(e.title_name);
      std::string path_lower = ToLower(xe::path_to_utf8(e.path));
      if (title_lower.find(filter_lower_) == std::string::npos &&
          path_lower.find(filter_lower_) == std::string::npos) {
        continue;
      }
    }
    if (category_key_ != "all") {
      const auto keys = EntryCategories(e);
      if (std::find(keys.begin(), keys.end(), category_key_) == keys.end()) {
        continue;
      }
    }
    visible_indices_.push_back(i);
  }

  std::vector<ui::GameGrid::Item> items;
  items.reserve(visible_indices_.size());
  for (size_t idx : visible_indices_) {
    const auto& e = entries_[idx];
    ui::GameGrid::Item item;
    // Cards not decoded yet leave this empty and the grid draws the
    // placeholder until ProcessIconChunk fills them in.
    item.card = e.card;
    item.label = e.title_name.empty() ? _("File Corrupted")
                                      : wxString::FromUTF8(e.title_name);
    if (e.discs.size() > 1) {
      item.sublabel = wxString::Format(_("(%zu discs)"), e.discs.size());
    }
    // The card shows a shortened title and a colored dot; spell both out.
    const wxString version = wxString::FromUTF8(VersionToString(e.version));
    item.tooltip = item.label + "\n" +
                   wxString::Format(_("Version: %s"), version) + "\n" +
                   CompatStateName(GetEntryCompatState(e));
    if (!e.path.empty()) {
      item.tooltip += "\n" + wxString::FromUTF8(xe::path_to_utf8(e.path));
    }
    items.push_back(std::move(item));
  }
  grid_->SetItems(std::move(items));

  // Sorting and filtering rebuild every card, so re-find what was selected;
  // the info pane would otherwise blank on each keystroke. Restoring it is
  // not the user picking a game, so it is done without notifying.
  if (selected_key_.title_id) {
    for (size_t r = 0; r < visible_indices_.size(); ++r) {
      if (entries_[visible_indices_[r]].key() == selected_key_) {
        grid_->SetSelection(static_cast<int>(r), /*notify=*/false);
        grid_->EnsureVisible(static_cast<int>(r));
        break;
      }
    }
  }
  PopulateDashboard();
  RefreshInfoPane();
  StartIconLoad();
}

}  // namespace app
}  // namespace xe
