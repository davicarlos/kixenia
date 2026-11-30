/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_GAME_LIST_PANEL_WX_H_
#define XENIA_UI_GAME_LIST_PANEL_WX_H_

#include <array>
#include <atomic>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <wx/bitmap.h>
#include <wx/panel.h>
#include <wx/srchctrl.h>
#include <wx/timer.h>

#include "xenia/app/game_compat_db.h"
#include "xenia/app/game_library.h"
#include "xenia/ui/avatar_wx.h"
#include "xenia/ui/game_dashboard_wx.h"
#include "xenia/ui/game_grid_wx.h"
#include "xenia/ui/game_catalog.h"
#include "xenia/ui/game_info_panel_wx.h"

class wxButton;
class wxChoice;
class wxSplitterWindow;

class wxMenu;

namespace xe {
namespace app {

class EmulatorWindow;

class GameListPanel : public wxPanel {
 public:
  // Card grids have no column headers, so the order comes from a picker.
  enum class SortKey { kLastPlayed, kTitle, kStatus };

  using LaunchCallback = std::function<void(const std::filesystem::path&)>;

  GameListPanel(wxWindow* parent, EmulatorWindow* emulator_window);
  ~GameListPanel() override;

  void Reload();
  void SetLaunchCallback(LaunchCallback cb) { launch_cb_ = std::move(cb); }
  // Returns the selected title's path, or empty if nothing selected.
  std::filesystem::path GetSelectedPath() const;

  // Which way a d-pad or arrow press moves the selection.
  using Direction = ui::GameGrid::Direction;
  // Moves one card. Selects an end card if nothing was selected.
  void MoveSelection(Direction direction);
  // Launches the selected title via the launch callback (if one is wired).
  void ActivateSelected();
  void FocusSearch();
  // Dashboard only: turns the selected cover over to its details.
  void FlipSelected();
  // Dashboard only: turns a turned cover back (the pad's B).
  void TurnBack();
  // Dashboard only: a page of games at a time (the pad's bumpers).
  void JumpSelection(int pages);
  // The next (+1) or previous (-1) category of the library, wrapping.
  void CycleCategory(int delta);
  // Dashboard only: turns the avatar at |rate| (the right stick, -1 to 1).
  void TurnAvatar(double rate);
  // Opens the avatar editor for the signed-in player (slot 0): the console
  // avatar's when the dashboard shows one, else the drawn figure's.
  void OpenAvatarEditor();

 private:
  struct Disc {
    std::filesystem::path path;
  };
  struct Entry {
    uint32_t title_id = 0;
    // Two releases of one title are separate entries; the pair identifies
    // which library folder this row came from.
    uint32_t version = 0;
    std::string title_name;
    std::filesystem::path path;
    std::vector<Disc> discs;
    time_t last_run_time = 0;
    // Art with the compat badge burned in, at card size. Built on demand.
    wxBitmap card;
    uint32_t achievements_total = 0;
    uint32_t achievements_unlocked = 0;
    uint32_t gamerscore_total = 0;
    uint32_t gamerscore_earned = 0;
    uint32_t avatar_awards_possible = 0;
    uint32_t avatar_awards_earned = 0;
    // Every avatar award definition the profile lists for the title.
    std::vector<ui::GameDashboard::AvatarAward> avatar_award_list;
    // Every achievement the profile lists for the title.
    std::vector<ui::GameDashboard::Achievement> achievement_list;

    LibraryKey key() const { return {title_id, version}; }
  };

  // Selected entry, or nullptr if none.
  const Entry* SelectedEntry() const;

  // Launches `path` if it exists, else offers to browse for a replacement and
  // drops the stale `path` from the release it belonged to.
  void LaunchOrPrompt(const LibraryKey& key, const std::filesystem::path& path);

  // Stamps `key` as launched now, in the library and in the loaded row.
  void MarkPlayed(const LibraryKey& key);

  // Retargets the info pane at whatever is selected now.
  void RefreshInfoPane();
  // Splits the pane back in, or folds it away when nothing is selected.
  void ShowInfoPane(bool show);
  // The pane's width for a given panel width, honouring a dragged sash.
  int PaneWidthFor(int width) const;
  // Repositions the sash so the pane keeps its share after a resize.
  void ApplySashPosition();

  void OnSearch(wxCommandEvent& event);
  void OnItemActivated(int index);
  void OnSelectionChanged(bool clicked);
  void OnSortChanged();
  // Compat DB state for `e`, optimistically upgraded by the user's local
  // achievement progress (10%+ promotes Unknown to Gameplay; 80%+ promotes
  // anything to Playable).
  CompatState GetEntryCompatState(const Entry& e) const;
  void SortEntries();
  // Card art at icon_size_px_ with the compat badge composited into a corner.
  wxBitmap MakeCard(const Entry& entry) const;

  // From library_sort / library_sort_descending in the constructor.
  SortKey sort_key_ = SortKey::kTitle;
  bool sort_descending_ = false;
  void OnItemContextMenu(int index);
  void Repopulate();
  void LoadTimestampsFromProfiles();
  void StartIconLoad();
  void ProcessIconChunk(size_t start, int gen);
  void UpdateSearchPlaceholder();

  // Switches between the dashboard carousel and the card grid.
  void SetDashboardMode(bool dashboard);
  // Shows whichever view is active once loading is done.
  void ShowActiveView();
  // Feeds the dashboard the rows the grid shows, in the same order.
  void PopulateDashboard();
  // Reads the player in slot 0 and their saved avatar.
  void RefreshPlayer();
  // Builds the profile's console avatar for the dashboard, from its
  // manifest and an AvatarAssetPack found next to a game in the library.
  void RefreshConsoleAvatar();
  // Records, in the background, the avatar awards of every library release
  // that has no record yet (a game just added, or one from before records),
  // so the dashboard never opens a game to show them.
  void RecordMissingAvatarAwards();
  // The folder of a release's award record in the library.
  std::filesystem::path AwardRecordDir(const LibraryKey& key) const;
  // The same for the dashboard themes the release ships.
  std::filesystem::path ThemeRecordDir(const LibraryKey& key) const;
  // The release's own background (nxebg of its nxeart), from that record.
  std::filesystem::path GameArtPath(const LibraryKey& key) const;
  // Where the dashboard keeps the theme chosen as its background: its
  // wallpapers and theme.toml (name and source).
  std::filesystem::path DashboardThemeDir() const;
  // The "Dashboard background" submenu: the plain background, the themes
  // games ship and the ones installed.
  void AppendBackgroundMenu(wxMenu& menu);
  // Keeps |wallpapers| as the background and shows them; none for the
  // plain background.
  void SetDashboardTheme(const std::string& name, const std::string& source,
                         const std::vector<std::vector<uint8_t>>& wallpapers);
  void LoadDashboardTheme();
  void ShowContextMenu(wxMenu& menu);
  // The first AvatarAssetPack next to a game in the library.
  std::filesystem::path FindAvatarAssetPack() const;
  // Whether the avatar item |asset_id| is installed (an earned award).
  bool IsAvatarItemInstalled(const std::array<uint8_t, 16>& asset_id) const;
  // The console avatar wearing an award, for the dashboard's preview.
  // Puts an earned award on the profile's avatar (XamAvatarWearNow).
  void WearAvatarAward(const ui::GameDashboard::AvatarAward& award);
  std::shared_ptr<const ui::ConsoleAvatarModel> PreviewAvatarAward(
      const ui::GameDashboard::AvatarAward& award,
      const std::vector<uint8_t>& strb, bool* stand_in);
  std::filesystem::path AvatarPath() const;

  // A group of the library: everything, a collection the library and the
  // profile make on their own (recently played, never played...), or what
  // the marketplace catalog says (genre, Kinect, publisher, decade).
  struct Category {
    std::string key;
    wxString label;
    size_t count = 0;
  };
  // The keys of the categories |entry| belongs to, "all" included.
  std::vector<std::string> EntryCategories(const Entry& entry);
  // What the catalog cache says about |title_id|, read once.
  const ui::CatalogInfo* CatalogFor(uint32_t title_id);
  std::filesystem::path CatalogDir() const;
  // Counts the categories again and refreshes both selectors; the list
  // too when a category is chosen and its members may have changed.
  void RebuildCategories();
  void SelectCategory(size_t index);
  // The editor of the profile's console avatar; saves the manifest to the
  // profile and shows the new avatar.
  void OpenConsoleAvatarEditor();

  EmulatorWindow* emulator_window_;
  wxSplitterWindow* splitter_ = nullptr;
  wxPanel* list_side_ = nullptr;
  GameInfoPanel* info_panel_ = nullptr;
  wxSearchCtrl* search_ = nullptr;
  wxChoice* sort_choice_ = nullptr;
  wxChoice* category_choice_ = nullptr;
  std::vector<Category> categories_;
  // The chosen category; "all" shows everything.
  std::string category_key_ = "all";
  // Catalog answers by title (an empty entry when there is none yet).
  std::map<uint32_t, std::optional<ui::CatalogInfo>> catalog_;
  // Catalog answers keep arriving after the list loads; they are counted in
  // a moment, not one by one.
  wxTimer category_timer_;
  wxButton* sort_dir_button_ = nullptr;
  ui::GameGrid* grid_ = nullptr;
  ui::GameDashboard* dashboard_ = nullptr;
  wxButton* view_button_ = nullptr;
  bool dashboard_mode_ = true;
  bool loaded_ = false;
  uint64_t player_xuid_ = 0;
  wxString player_name_;
  ui::AvatarStyle avatar_;
  // The manifest the console avatar was last built from, to build it again
  // only when it changes.
  std::vector<uint8_t> console_manifest_;
  // Whose profile console_manifest_ is (0: nobody signed in).
  uint64_t console_manifest_xuid_ = 0;
  // The award recorder: one pass at a time; a request during a pass makes
  // it run again after.
  std::thread award_recorder_;
  std::atomic<bool> award_recorder_stop_ = false;
  std::atomic<bool> award_recorder_busy_ = false;
  bool award_recorder_again_ = false;
  // Award previews already built for that manifest, by asset id, and
  // whether another avatar wears it.
  std::map<std::array<uint8_t, 16>,
           std::pair<std::shared_ptr<const ui::ConsoleAvatarModel>, bool>>
      award_previews_;
  // Avatars that try on awards made for the other body, by body type (1
  // male, 2 female), made once a session.
  std::array<std::vector<uint8_t>, 3> stand_in_manifests_;
  wxPanel* loading_panel_ = nullptr;
  // The pane's share of the width. Kept as a fraction rather than a pixel
  // count so folding it away, or resizing the window while it is folded,
  // cannot leave a width that was right for some other window size. Zero
  // until the user drags the sash; before that the default share applies.
  double pane_fraction_ = 0.0;
  // Set while our own size handler runs, so the splitter's internal sash
  // adjustments are not mistaken for the user dragging it.
  bool in_resize_ = false;
  // Set by the pane's close button. Sorting and filtering leave it shut;
  // picking a game clears it.
  bool info_pane_closed_ = false;
  wxTimer pane_open_timer_;
  // Survives the entries_ rebuild so sort/filter/reload can restore the row.
  LibraryKey selected_key_;
  std::vector<Entry> entries_;
  std::vector<size_t> visible_indices_;
  LaunchCallback launch_cb_;
  std::string filter_lower_;
  // Bumped on each Reload so in-flight icon-load chunks abort.
  int icon_load_generation_ = 0;
  // Resolved at construction time from the panel's monitor; used for sizing
  // bitmaps, column widths, and the row height so the list grows with the
  // current display's DPI scale.
  int icon_size_px_ = 0;
  wxBitmap not_played_placeholder_;
  std::array<wxBitmap, 5> compat_balls_;
};

}  // namespace app
}  // namespace xe

#endif  // XENIA_UI_GAME_LIST_PANEL_WX_H_
