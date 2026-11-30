/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_GAME_DASHBOARD_WX_H_
#define XENIA_UI_GAME_DASHBOARD_WX_H_

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <vector>

#include <wx/bitmap.h>
#include <wx/colour.h>
#include <wx/image.h>
#include <wx/timer.h>
#include <wx/window.h>

#include "xenia/ui/avatar_wx.h"
#include "xenia/ui/game_details.h"
#include "xenia/ui/window_snapshot_wx.h"

class wxGraphicsContext;

namespace xe {
namespace ui {

class ConsoleAvatarModel;

// Full-window game library in the style of a console dashboard: a carousel of
// box covers, the selected one in front, which turns over to show the game's
// details on its back. The player's avatar stands in a corner and opens its
// editor when clicked.
//
// Owner-drawn with wxGraphicsContext and animated by a timer that only runs
// while something moves (and slowly, for the avatar's idle sway, while shown).
class GameDashboard : public wxWindow, public SnapshotSource {
 public:
  // One avatar award definition of a title, as the profile has it.
  struct AvatarAward {
    std::array<uint8_t, 16> asset_id = {};
    wxString name;
    // The earned description, or the one shown before it is earned.
    wxString text;
    // When it was earned, empty when the record has no time.
    wxString date;
    uint8_t body = 0;  // 1 masculine, 2 feminine, 3 both
    bool earned = false;
    bool secret = false;
    // The image the profile keeps for an earned award, PNG.
    std::vector<uint8_t> image;
  };

  // One achievement of a title, as the profile has it.
  struct Achievement {
    wxString name;
    // The earned description, or the one shown before it is earned.
    wxString text;
    // When it was earned, empty when the record has no time.
    wxString date;
    uint32_t gamerscore = 0;
    bool earned = false;
    bool secret = false;
    // The image the profile keeps for an earned achievement, PNG.
    std::vector<uint8_t> image;
  };

  struct Item {
    wxString title;
    uint32_t title_id = 0;
    uint32_t version = 0;
    wxString version_text;
    std::filesystem::path path;
    size_t disc_count = 0;
    wxString compat_label;
    wxColour compat_colour;
    // False while nobody has reported how the game runs: its label then
    // says "Unknown", which the dashboard leaves out.
    bool compat_known = true;
    // Empty when never played.
    wxString last_played;
    // Empty when the title has no achievements recorded.
    wxString achievements;
    // "earned / possible" avatar awards, empty when the title has none
    // recorded, and every definition the profile lists.
    wxString avatar_awards;
    std::vector<AvatarAward> avatar_award_list;
    // Every achievement the profile lists, empty before the title ran.
    std::vector<Achievement> achievement_list;
    // The library's 64x64 title art, used when there is no cover.
    std::filesystem::path icon_path;
    // The library's record of the awards the game ships
    // (kernel::util::SaveAvatarAwardsRecord); empty when there is none.
    std::filesystem::path award_record_dir;
    // The game's own background (nxebg.jpg of its nxeart), empty when it
    // has none or it isn't recorded yet.
    std::filesystem::path background_art;
  };

  explicit GameDashboard(wxWindow* parent);
  ~GameDashboard() override;

  void PaintSnapshot(wxDC& dc) override { Render(dc); }

  // Replaces the contents; keeps loaded covers for titles still present.
  void SetItems(std::vector<Item> items);
  size_t GetItemCount() const { return slots_.size(); }

  int GetSelection() const { return selection_; }
  void SetSelection(int index, bool notify = true);
  void MoveSelection(int delta);
  // Left or right: across the awards on a turned card that has them, as the
  // console's game details do, else to the next game.
  void Navigate(int delta);
  // Up or down through the back of a turned card, |steps| lines at a time.
  // False when no card is turned over.
  bool ScrollDetails(int steps);
  // Turns the selected cover over, or back.
  void ToggleFlip();
  void SetFlipped(bool flipped);
  bool IsFlipped() const { return flip_target_ > 0.5; }
  // What the carousel says when it has no cards (no games, or none that
  // match a search).
  void SetEmptyText(const wxString& text);

  // Where box art downloaded for games without a cover file is kept, and
  // whether to download it on its own when a card comes into view.
  // The same for what the marketplace catalog says about each game (genre,
  // Kinect, publisher...), cached under |catalog_dir|.
  void SetCoverDownloads(const std::filesystem::path& cache_dir,
                         bool automatic,
                         const std::filesystem::path& catalog_dir = {});
  // Whether card |index| shows art that came, or could come, from the
  // network (it has no cover file of its own), and whether it has some yet.
  bool CanDownloadCover(int index, bool* has_download = nullptr) const;
  // Fetches the next cover in the sources' list for card |index|, replacing
  // the one it shows.
  void DownloadAnotherCover(int index);

  void SetPlayer(const wxString& name, const AvatarStyle& style);
  // The profile's console avatar, drawn in place of the dashboard's own
  // figure while set.
  void SetConsoleAvatar(std::shared_ptr<const ConsoleAvatarModel> model);
  // A theme's wallpapers (JPEG files) drawn as the background, one after
  // another, as the 17559 dashboard shows a theme; none for the plain one.
  void SetWallpapers(const std::vector<std::filesystem::path>& files);
  // Draws the selected game's own background, as the 17559 dashboard does
  // for the game in the tray, over the wallpapers or the plain background.
  void SetFollowGameArt(bool follow);
  void SetBackgroundArt(uint32_t title_id, uint32_t version,
                        const std::filesystem::path& art);
  // The library wrote the award record of a release: read it again.
  void AvatarAwardsRecorded(uint32_t title_id, uint32_t version);

  // The library's categories, shown as a row of tabs in the top bar, and
  // the one chosen. A click or Tab picks another (the list reports it back
  // with SetCategories once it has changed what it shows).
  void SetCategories(std::vector<wxString> labels, int selected);
  void SetCategoryChangedCallback(std::function<void(int)> cb) {
    category_changed_cb_ = std::move(cb);
  }
  // Asks the catalog about every title that has no answer yet, one at a
  // time in the background; each answer is reported through the callback.
  void PrefetchCatalog(const std::vector<uint32_t>& title_ids);
  void SetCatalogFetchedCallback(std::function<void(uint32_t)> cb) {
    catalog_fetched_cb_ = std::move(cb);
  }

  void SetSelectionChangedCallback(std::function<void()> cb) {
    selection_changed_cb_ = std::move(cb);
  }
  void SetActivatedCallback(std::function<void(int)> cb) {
    activated_cb_ = std::move(cb);
  }
  void SetContextMenuCallback(std::function<void(int)> cb) {
    context_menu_cb_ = std::move(cb);
  }
  // A click on the drawn figure, or a double click on the console avatar
  // (whose editor is a bigger step than the figure's).
  void SetAvatarClickedCallback(std::function<void()> cb) {
    avatar_clicked_cb_ = std::move(cb);
  }
  bool HasConsoleAvatar() const { return bool(console_avatar_); }
  // Turns the avatar at |rate| (-1 to 1, the right stick sideways), as the
  // console's avatar editor does; 0 stops. Left alone a while, it comes back
  // to face the carousel.
  void SetAvatarTurn(double rate);
  // The console avatar wearing an award, for the preview shown while the
  // pointer is on the award: given the award and its STRB (from the game's
  // AvatarAwards, empty when not found). Sets |stand_in| when the profile's
  // avatar can't wear it (an award for the other body) and another avatar
  // wears it. Null when there is nothing to show.
  using AwardPreviewCallback =
      std::function<std::shared_ptr<const ConsoleAvatarModel>(
          const AvatarAward& award, const std::vector<uint8_t>& strb,
          bool* stand_in)>;
  void SetAwardPreviewCallback(AwardPreviewCallback cb) {
    award_preview_cb_ = std::move(cb);
  }
  // Puts an earned award on the profile's avatar for good, as the console's
  // XamAvatarWearNow does. Offered by a right click on the award.
  void SetAwardWearCallback(std::function<void(const AvatarAward&)> cb) {
    award_wear_cb_ = std::move(cb);
  }
  // Whether the avatar item |asset_id| is installed, which an earned award
  // is: tells which awards are earned when the profile doesn't list them.
  void SetAwardInstalledCallback(
      std::function<bool(const std::array<uint8_t, 16>& asset_id)> cb) {
    award_installed_cb_ = std::move(cb);
  }

 private:
  struct Slot {
    Item item;
    // Loaded on demand for cards near the selection.
    bool details_loaded = false;
    GameDetails details;
    // Cover art at a fixed working height; drawn scaled.
    wxBitmap cover;
    // Mirrored, faded copy of the cover's lower edge.
    wxBitmap reflection;
    bool cover_loaded = false;
    // A worker is decoding the cover.
    bool cover_pending = false;
    // The award icons, by the award's index in item.avatar_award_list: the
    // profile's image for earned ones, else the icon.png of the award's
    // package in the game's AvatarAwards. Loaded with the details.
    std::vector<wxBitmap> award_icons;
    // The awards' STRBs, by the same index; empty when the package isn't
    // there.
    std::vector<std::vector<uint8_t>> award_assets;
    // The award list came from the library's record, not the profile.
    bool award_list_from_record = false;
    // The achievement icons, by index in item.achievement_list: earned ones
    // have the profile's image. Loaded with the details.
    std::vector<wxBitmap> achievement_icons;
    // The game's icon (the library's 64x64 title art).
    wxBitmap title_icon;
  };

  // Card rectangle (unscaled) for the selected card, from the window size.
  wxRect2DDouble CenterCardRect() const;
  // Where card `index` sits for the current scroll position, its scale and
  // how far it is dimmed. False when it is off screen.
  struct Placement {
    wxRect2DDouble rect;
    double depth = 0;  // 0 at centre, grows outwards
  };
  bool PlaceCard(int index, Placement& out) const;
  int HitTestCard(const wxPoint& point) const;
  wxRect AvatarRect() const;

  // |preloaded| is the details a worker read, to avoid reading them again.
  void EnsureDetails(Slot& slot, const GameDetails* preloaded = nullptr);
  // Hands the missing covers nearest the selection to the worker, a couple
  // at a time. True while any is being decoded.
  bool LoadNextCover();
  // A cover the worker decoded, for the release with that path.
  struct DecodedCover;
  void OnCoverDecoded(const std::shared_ptr<DecodedCover>& cover);
  // Follows the selected game's background once the carousel settles,
  // having the worker decode it first.
  void UpdateBackgroundArt();
  // Runs |job| on the worker thread; it reports back with CallAfter.
  void RunInBackground(std::function<void()> job);
  // Queues the download of cover |choice| of |title_id|; one at a time per
  // title.
  void FetchCover(uint32_t title_id, int choice);
  void OnCoverFetched(uint32_t title_id, bool saved);
  // Asks the catalog about |title_id| once, in the background.
  void FetchCatalog(uint32_t title_id);
  void OnCatalogFetched(uint32_t title_id);
  wxBitmap MakeFallbackCover(const Slot& slot) const;

  void DrawBackground(wxGraphicsContext* gc, const wxSize& size) const;
  void DrawCardFront(wxGraphicsContext* gc, const Slot& slot,
                     const wxRect2DDouble& rect, bool selected) const;
  void DrawCardBack(wxGraphicsContext* gc, Slot& slot,
                    const wxRect2DDouble& rect);
  void DrawHud(wxGraphicsContext* gc, const wxSize& size) const;
  void DrawPlayer(wxGraphicsContext* gc) const;

  // The award under the pointer (-1 for none), and the avatar previewing it
  // once the pointer rests on it: building one takes a moment.
  void SetHoverAward(int award);
  void BuildAwardPreview();
  void StartAnimation();
  void OnTimer();
  void OnPaint(wxPaintEvent& event);
  void Render(wxDC& dc);
  void OnMouse(wxMouseEvent& event);
  void OnKeyDown(wxKeyEvent& event);

  std::vector<Slot> slots_;

  int selection_ = -1;
  // Fractional index the carousel is centred on, eased towards selection_.
  double scroll_ = 0.0;
  // 0 shows the front, 1 the back.
  double flip_ = 0.0;
  double flip_target_ = 0.0;
  // Seconds since construction, for the idle animations.
  double clock_ = 0.0;
  std::chrono::steady_clock::time_point last_tick_;

  wxString player_name_;
  AvatarStyle avatar_;
  std::shared_ptr<const ConsoleAvatarModel> console_avatar_;
  // The console avatar takes longer to draw than a frame, so it is drawn
  // at a lower rate and the last image reused in between.
  mutable wxBitmap console_frame_;
  mutable wxSize console_frame_size_;
  mutable double console_frame_clock_ = -1;
  mutable double console_ground_ = 0, console_scale_ = 1;
  wxString empty_text_;
  // Wheel rotation not yet turned into a step (touchpads send small ones).
  int wheel_rotation_ = 0;
  // The last left click turned the selected card; a double click undoes it.
  bool click_flipped_ = false;
  // When the window was last resized: the background is scaled again once
  // that settles, and stretched until then.
  double resized_at_ = -10;
  bool avatar_hover_ = false;
  // 0..1, eased towards 1 while the pointer is over the avatar.
  double wave_ = 0.0;
  // The stick's turn: its rate, the angle it added, how long since it was
  // last held, and how much of the idle sway shows (none while turned).
  double turn_rate_ = 0.0;
  double turn_yaw_ = 0.0;
  double turn_idle_ = 10.0;
  double sway_ = 1.0;
  int hover_card_ = -1;
  // The award icons of the turned card and the award under the pointer.
  mutable std::vector<wxRect2DDouble> award_rects_;
  // The scrolling part of the turned card: where it is on screen, how tall
  // its contents are, and how far they are scrolled (eased towards the
  // target).
  wxRect2DDouble back_view_;
  double back_content_h_ = 0;
  double back_line_ = 1;
  double back_scroll_ = 0;
  double back_scroll_target_ = 0;
  int hover_award_ = -1;
  // The theme's wallpapers, and the same scaled to cover the window.
  std::vector<wxImage> wallpapers_;
  mutable std::vector<wxBitmap> wallpaper_frames_;
  mutable wxSize wallpaper_size_;
  bool follow_game_art_ = false;
  // Game backgrounds scaled to the window, by file, and the one shown and
  // the one it fades from.
  std::map<std::filesystem::path, wxBitmap> art_frames_;
  wxSize art_size_;
  // The art the selection asks for, the one shown and the one it fades
  // from, and those the worker is decoding.
  std::filesystem::path art_wanted_, art_shown_, art_previous_;
  std::vector<std::filesystem::path> art_pending_;
  double art_changed_ = -10;
  // The console avatar wearing the award under the pointer, drawn in place
  // of the profile's while set, and what it wears.
  std::shared_ptr<const ConsoleAvatarModel> preview_avatar_;
  // When it was shown: an award's animation starts from its first frame.
  double preview_started_ = 0;
  // When to build the preview of the award under the pointer; negative when
  // there is none to build.
  double preview_due_ = -1;
  wxString preview_label_;

  wxTimer timer_;

  // Runs queued jobs one at a time on a thread of its own.
  class JobThread {
   public:
    JobThread();
    ~JobThread() { Stop(); }
    void Post(std::function<void()> job);
    // Drops what is queued and waits for the running job.
    void Stop();

   private:
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> jobs_;
    bool stop_ = false;
  };
  // Decodes covers and backgrounds off the UI thread.
  JobThread worker_;
  // Downloads covers, slow enough to keep apart from the decoding.
  JobThread fetcher_;
  // Asks the catalog, apart from the covers: the whole library is asked
  // once, and the covers in view mustn't wait behind it.
  JobThread catalog_fetcher_;
  std::atomic<bool> fetch_cancel_ = false;
  std::filesystem::path cover_cache_;
  bool cover_auto_download_ = false;
  // Titles being downloaded, and which cover of the list each one shows.
  std::set<uint32_t> covers_fetching_;
  std::filesystem::path catalog_cache_;
  std::set<uint32_t> catalogs_fetching_;
  std::map<uint32_t, int> cover_choice_;

  std::function<void()> selection_changed_cb_;
  std::function<void(int)> category_changed_cb_;
  std::function<void(uint32_t)> catalog_fetched_cb_;
  std::vector<wxString> categories_;
  int category_ = 0;
  // Where each tab was drawn, for clicks.
  mutable std::vector<wxRect2DDouble> category_rects_;
  std::function<void(int)> activated_cb_;
  std::function<void(int)> context_menu_cb_;
  std::function<void()> avatar_clicked_cb_;
  AwardPreviewCallback award_preview_cb_;
  std::function<void(const AvatarAward&)> award_wear_cb_;
  std::function<bool(const std::array<uint8_t, 16>&)> award_installed_cb_;
};

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_GAME_DASHBOARD_WX_H_
