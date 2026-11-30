/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2025 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/xam/ui/gamercard_ui.h"
#include "xenia/base/i18n.h"
#include "xenia/base/png_utils.h"
#include "xenia/ui/file_picker.h"

namespace xe {
namespace kernel {
namespace xam {
namespace ui {

constexpr float leftSideTextObjectAlignment = 100.f;
constexpr float rightSideTextObjectAlignment = 140.f;
// Because all these ENUM->NAME conversions will be used only here there is no
// reason to store them somewhere globally available.
// Names are marked for the catalog here and translated when drawn.
static constexpr const char* XLanguageName[] = {
    nullptr,
    XE_TR_NOOP("English"),
    XE_TR_NOOP("Japanese"),
    XE_TR_NOOP("German"),
    XE_TR_NOOP("French"),
    XE_TR_NOOP("Spanish"),
    XE_TR_NOOP("Italian"),
    XE_TR_NOOP("Korean"),
    XE_TR_NOOP("Traditional Chinese"),
    XE_TR_NOOP("Portuguese"),
    XE_TR_NOOP("Simplified Chinese"),
    XE_TR_NOOP("Polish"),
    XE_TR_NOOP("Russian")};

static constexpr const char* XOnlineCountry[] = {
    nullptr,
    XE_TR_NOOP("United Arab Emirates"),
    XE_TR_NOOP("Albania"),
    XE_TR_NOOP("Armenia"),
    XE_TR_NOOP("Argentina"),
    XE_TR_NOOP("Austria"),
    XE_TR_NOOP("Australia"),
    XE_TR_NOOP("Azerbaijan"),
    XE_TR_NOOP("Belgium"),
    XE_TR_NOOP("Bulgaria"),
    XE_TR_NOOP("Bahrain"),
    XE_TR_NOOP("Brunei Darussalam"),
    XE_TR_NOOP("Bolivia"),
    XE_TR_NOOP("Brazil"),
    XE_TR_NOOP("Belarus"),
    XE_TR_NOOP("Belize"),
    XE_TR_NOOP("Canada"),
    nullptr,
    XE_TR_NOOP("Switzerland"),
    XE_TR_NOOP("Chile"),
    XE_TR_NOOP("China"),
    XE_TR_NOOP("Colombia"),
    XE_TR_NOOP("Costa Rica"),
    XE_TR_NOOP("Czech Republic"),
    XE_TR_NOOP("Germany"),
    XE_TR_NOOP("Denmark"),
    XE_TR_NOOP("Dominican Republic"),
    XE_TR_NOOP("Algeria"),
    XE_TR_NOOP("Ecuador"),
    XE_TR_NOOP("Estonia"),
    XE_TR_NOOP("Egypt"),
    XE_TR_NOOP("Spain"),
    XE_TR_NOOP("Finland"),
    XE_TR_NOOP("Faroe Islands"),
    XE_TR_NOOP("France"),
    XE_TR_NOOP("Great Britain"),
    XE_TR_NOOP("Georgia"),
    XE_TR_NOOP("Greece"),
    XE_TR_NOOP("Guatemala"),
    XE_TR_NOOP("Hong Kong"),
    XE_TR_NOOP("Honduras"),
    XE_TR_NOOP("Croatia"),
    XE_TR_NOOP("Hungary"),
    XE_TR_NOOP("Indonesia"),
    XE_TR_NOOP("Ireland"),
    XE_TR_NOOP("Israel"),
    XE_TR_NOOP("India"),
    XE_TR_NOOP("Iraq"),
    XE_TR_NOOP("Iran"),
    XE_TR_NOOP("Iceland"),
    XE_TR_NOOP("Italy"),
    XE_TR_NOOP("Jamaica"),
    XE_TR_NOOP("Jordan"),
    XE_TR_NOOP("Japan"),
    XE_TR_NOOP("Kenya"),
    XE_TR_NOOP("Kyrgyzstan"),
    XE_TR_NOOP("Korea"),
    XE_TR_NOOP("Kuwait"),
    XE_TR_NOOP("Kazakhstan"),
    XE_TR_NOOP("Lebanon"),
    XE_TR_NOOP("Liechtenstein"),
    XE_TR_NOOP("Lithuania"),
    XE_TR_NOOP("Luxembourg"),
    XE_TR_NOOP("Latvia"),
    XE_TR_NOOP("Libya"),
    XE_TR_NOOP("Morocco"),
    XE_TR_NOOP("Monaco"),
    XE_TR_NOOP("Macedonia"),
    XE_TR_NOOP("Mongolia"),
    XE_TR_NOOP("Macau"),
    XE_TR_NOOP("Maldives"),
    XE_TR_NOOP("Mexico"),
    XE_TR_NOOP("Malaysia"),
    XE_TR_NOOP("Nicaragua"),
    XE_TR_NOOP("Netherlands"),
    XE_TR_NOOP("Norway"),
    XE_TR_NOOP("New Zealand"),
    XE_TR_NOOP("Oman"),
    XE_TR_NOOP("Panama"),
    XE_TR_NOOP("Peru"),
    XE_TR_NOOP("Philippines"),
    XE_TR_NOOP("Pakistan"),
    XE_TR_NOOP("Poland"),
    XE_TR_NOOP("Puerto Rico"),
    XE_TR_NOOP("Portugal"),
    XE_TR_NOOP("Paraguay"),
    XE_TR_NOOP("Qatar"),
    XE_TR_NOOP("Romania"),
    XE_TR_NOOP("Russian Federation"),
    XE_TR_NOOP("Saudi Arabia"),
    XE_TR_NOOP("Sweden"),
    XE_TR_NOOP("Singapore"),
    XE_TR_NOOP("Slovenia"),
    XE_TR_NOOP("Slovak Republic"),
    nullptr,
    XE_TR_NOOP("El Salvador"),
    XE_TR_NOOP("Syria"),
    XE_TR_NOOP("Thailand"),
    XE_TR_NOOP("Tunisia"),
    XE_TR_NOOP("Turkey"),
    XE_TR_NOOP("Trinidad And Tobago"),
    XE_TR_NOOP("Taiwan"),
    XE_TR_NOOP("Ukraine"),
    XE_TR_NOOP("United States"),
    XE_TR_NOOP("Uruguay"),
    XE_TR_NOOP("Uzbekistan"),
    XE_TR_NOOP("Venezuela"),
    XE_TR_NOOP("Viet Nam"),
    XE_TR_NOOP("Yemen"),
    XE_TR_NOOP("South Africa"),
    XE_TR_NOOP("Zimbabwe")};

static constexpr const char* AccountSubscription[] = {
    XE_TR_NOOP("None"),
    nullptr,
    nullptr,
    XE_TR_NOOP("Silver"),
    nullptr,
    nullptr,
    XE_TR_NOOP("Gold"),
    nullptr,
    nullptr,
    XE_TR_NOOP("Family")};

static constexpr const char* XGamerzoneName[] = {
    XE_TR_NOOP("None"),
    XE_TR_NOOP("Recreation"),
    XE_TR_NOOP("Pro"),
    XE_TR_NOOP("Family"),
    XE_TR_NOOP("Underground")};

static constexpr const char* PreferredColorOptions[] = {
    XE_TR_NOOP("None"),
    XE_TR_NOOP("Black"),
    XE_TR_NOOP("White"),
    XE_TR_NOOP("Yellow"),
    XE_TR_NOOP("Orange"),
    XE_TR_NOOP("Pink"),
    XE_TR_NOOP("Red"),
    XE_TR_NOOP("Purple"),
    XE_TR_NOOP("Blue"),
    XE_TR_NOOP("Green"),
    XE_TR_NOOP("Brown"),
    XE_TR_NOOP("Silver")};

static constexpr const char* ControllerVibrationOptions[] = {
    XE_TR_NOOP("Off"),
    nullptr,
    nullptr,
    XE_TR_NOOP("On")};

static constexpr const char* ControlSensitivityOptions[] = {
    XE_TR_NOOP("Medium"),
    XE_TR_NOOP("Low"),
    XE_TR_NOOP("High")};

static constexpr const char* GamerDifficultyOptions[] = {
    XE_TR_NOOP("Normal"),
    XE_TR_NOOP("Easy"),
    XE_TR_NOOP("Hard")};

static constexpr const char* AutoAimOptions[] = {
    XE_TR_NOOP("Off"),
    XE_TR_NOOP("On")};

static constexpr const char* AutoCenterOptions[] = {
    XE_TR_NOOP("Off"),
    XE_TR_NOOP("On")};

static constexpr const char* MovementControlOptions[] = {
    XE_TR_NOOP("Left Thumbstick"),
    XE_TR_NOOP("Right Thumbstick")};

static constexpr const char* YAxisInversionOptions[] = {
    XE_TR_NOOP("Off"),
    XE_TR_NOOP("On")};

static constexpr const char* TransmissionOptions[] = {
    XE_TR_NOOP("Automatic"),
    XE_TR_NOOP("Manual")};

static constexpr const char* CameraLocationOptions[] = {
    XE_TR_NOOP("Behind"),
    XE_TR_NOOP("In Front"),
    XE_TR_NOOP("Inside")};

static constexpr const char* BrakeControlOptions[] = {
    XE_TR_NOOP("Trigger"),
    XE_TR_NOOP("Button")};

static constexpr const char* AcceleratorControlOptions[] = {
    XE_TR_NOOP("Trigger"),
    XE_TR_NOOP("Button")};

static constexpr const char* GamerTypeOptions[] = {
    XE_TR_NOOP("None"),
    nullptr,
    nullptr,
    XE_TR_NOOP("Xbox 360 Launch Team"),
    XE_TR_NOOP("NXE Launch Team"),
    XE_TR_NOOP("360 + NXE Launch Team")};

// The translations of |items|, for a combo box; empty entries stay empty.
static std::vector<const char*> TranslateItems(const char* const items[],
                                               size_t item_count) {
  std::vector<const char*> translated(item_count, nullptr);
  for (size_t i = 0; i < item_count; ++i) {
    if (items[i]) {
      translated[i] = XE_TR(items[i]);
    }
  }
  return translated;
}

constexpr std::array<UserSettingId, 19> UserSettingsToLoad = {
    UserSettingId::XPROFILE_GAMER_TYPE,
    UserSettingId::XPROFILE_GAMER_YAXIS_INVERSION,
    UserSettingId::XPROFILE_OPTION_CONTROLLER_VIBRATION,
    UserSettingId::XPROFILE_GAMERCARD_ZONE,
    UserSettingId::XPROFILE_GAMERCARD_REGION,
    UserSettingId::XPROFILE_GAMER_DIFFICULTY,
    UserSettingId::XPROFILE_GAMER_CONTROL_SENSITIVITY,
    UserSettingId::XPROFILE_GAMER_PREFERRED_COLOR_FIRST,
    UserSettingId::XPROFILE_GAMER_PREFERRED_COLOR_SECOND,
    UserSettingId::XPROFILE_GAMER_ACTION_AUTO_AIM,
    UserSettingId::XPROFILE_GAMER_ACTION_AUTO_CENTER,
    UserSettingId::XPROFILE_GAMER_ACTION_MOVEMENT_CONTROL,
    UserSettingId::XPROFILE_GAMER_RACE_TRANSMISSION,
    UserSettingId::XPROFILE_GAMER_RACE_CAMERA_LOCATION,
    UserSettingId::XPROFILE_GAMER_RACE_BRAKE_CONTROL,
    UserSettingId::XPROFILE_GAMER_RACE_ACCELERATOR_CONTROL,
    UserSettingId::XPROFILE_GAMERCARD_USER_NAME,
    UserSettingId::XPROFILE_GAMERCARD_USER_BIO,
    UserSettingId::XPROFILE_GAMERCARD_MOTTO};

GamercardUI::GamercardUI(xe::ui::Window* window,
                         xe::ui::ImGuiDrawer* imgui_drawer,
                         KernelState* kernel_state, uint64_t xuid)
    : XamDialog(imgui_drawer),
      window_(window),
      kernel_state_(kernel_state),
      xuid_(xuid),
      is_signed_in_(kernel_state->xam_state()->GetUserProfile(xuid) !=
                    nullptr) {
  LoadGamercardInfo();
}

void GamercardUI::LoadStringSetting(UserSettingId setting_id, char* buffer) {
  const auto entry = xe::to_utf8(std::get<std::u16string>(
      gamercardOriginalValues_.gpd_settings[setting_id]));

  std::memcpy(buffer, entry.c_str(), entry.size());
}

void GamercardUI::LoadGamercardInfo() {
  const auto account_data =
      kernel_state()->xam_state()->profile_manager()->GetAccount(xuid_);

  std::memcpy(gamercardOriginalValues_.gamertag,
              account_data->GetGamertagString().c_str(),
              account_data->GetGamertagString().size());

  gamercardOriginalValues_.country = account_data->GetCountry();
  gamercardOriginalValues_.language = account_data->GetLanguage();

  gamercardOriginalValues_.is_live_enabled = account_data->IsLiveEnabled();

  const std::string online_xuid_hex =
      string_util::to_hex_string(account_data->GetOnlineXUID());

  std::memcpy(gamercardOriginalValues_.online_xuid, online_xuid_hex.c_str(),
              online_xuid_hex.size());

  std::memcpy(gamercardOriginalValues_.online_domain,
              account_data->GetOnlineDomain().data(),
              account_data->GetOnlineDomain().size());

  gamercardOriginalValues_.account_subscription_tier =
      account_data->GetSubscriptionTier();

  if (is_signed_in_) {
    // GPD settings to load
    for (const auto setting_id : UserSettingsToLoad) {
      LoadSetting(setting_id);
    }

    const auto gamer_icon =
        kernel_state()->xam_state()->GetUserProfile(xuid_)->GetProfileIcon(
            XTileType::kGamerTile);

    gamercardOriginalValues_.profile_icon.assign(gamer_icon.begin(),
                                                 gamer_icon.end());

    gamercardOriginalValues_.icon_texture =
        imgui_drawer()->LoadImGuiIcon(gamer_icon).release();

    LoadStringSetting(UserSettingId::XPROFILE_GAMERCARD_USER_NAME,
                      gamercardOriginalValues_.gamer_name);

    LoadStringSetting(UserSettingId::XPROFILE_GAMERCARD_MOTTO,
                      gamercardOriginalValues_.gamer_motto);

    LoadStringSetting(UserSettingId::XPROFILE_GAMERCARD_USER_BIO,
                      gamercardOriginalValues_.gamer_bio);
  }

  gamercardValues_ = gamercardOriginalValues_;
}

void GamercardUI::LoadSetting(UserSettingId setting_id) {
  const auto setting = kernel_state()->xam_state()->user_tracker()->GetSetting(
      kernel_state()->xam_state()->GetUserProfile(xuid_), kDashboardID,
      static_cast<uint32_t>(setting_id));

  if (!setting) {
    return;
  }

  gamercardOriginalValues_.gpd_settings[setting_id] =
      setting.value().get_host_data();
}

void GamercardUI::DrawInputTextBox(
    std::string label, char* buffer, size_t buffer_size, float alignment,
    std::function<bool(std::span<char>)> on_input_change) {
  ImGui::TextUnformatted(XE_TR(label).c_str());
  ImGui::SameLine(alignment);

  const ImVec2 input_field_pos = ImGui::GetCursorScreenPos();

  ImGui::InputText(fmt::format("###{}", label).c_str(), buffer, buffer_size);

  if (on_input_change) {
    if (!on_input_change({buffer, buffer_size})) {
      const ImVec2 item_size = ImGui::GetItemRectSize();
      const ImVec2 end_pos = ImVec2(input_field_pos.x + item_size.x,
                                    input_field_pos.y + item_size.y);

      ImDrawList* draw_list = ImGui::GetWindowDrawList();

      draw_list->AddRect(input_field_pos, end_pos, IM_COL32(255, 0, 0, 200),
                         0.0f, 0, 2.0f);
    }
  }
}

void GamercardUI::DrawSettingComboBox(UserSettingId setting_id,
                                      std::string label,
                                      const char* const items[], int item_count,
                                      float alignment) {
  ImGui::Text("%s:", XE_TR(label).c_str());
  ImGui::SameLine(alignment);

  if (gamercardValues_.gpd_settings.contains(setting_id)) {
    auto entry = &std::get<int32_t>(gamercardValues_.gpd_settings[setting_id]);

    const auto translated_items = TranslateItems(items, item_count);
    ImGui::Combo(fmt::format("###{}", label).c_str(),
                 reinterpret_cast<int*>(entry), translated_items.data(),
                 item_count);
  } else {
    ImGui::BeginDisabled();
    int empty = 0;
    ImGui::Combo(fmt::format("###{}", label).c_str(), &empty, items, 0);
    ImGui::EndDisabled();
  }
}

void GamercardUI::SelectNewIcon() {
  std::filesystem::path path;

  auto file_picker = xe::ui::FilePicker::Create();
  file_picker->set_mode(xe::ui::FilePicker::Mode::kOpen);
  file_picker->set_type(xe::ui::FilePicker::Type::kFile);
  file_picker->set_multi_selection(false);
  file_picker->set_title(XE_TR("Select PNG Image"));
  file_picker->set_extensions({{XE_TR("PNG Image"), "*.png"}});

  if (file_picker->Show(window_)) {
    auto selected_files = file_picker->selected_files();
    if (!selected_files.empty()) {
      path = selected_files[0];
    }

    if (IsFilePngImage(path)) {
      const auto res = GetImageResolution(path);

      if (res == kernel::xam::kProfileIconSizeSmall ||
          res == kernel::xam::kProfileIconSize) {
        gamercardValues_.profile_icon = ReadPngFromFile(path);
        gamercardValues_.icon_texture =
            imgui_drawer()
                ->LoadImGuiIcon(gamercardValues_.profile_icon)
                .release();
      }
    }
  }
}

void GamercardUI::DrawBaseSettings(ImGuiIO& io) {
  ImGui::SeparatorText(XE_TR("Profile Settings"));

  DrawInputTextBox(
      XE_TR_NOOP("Gamertag:"), gamercardValues_.gamertag,
      std::size(gamercardValues_.gamertag), leftSideTextObjectAlignment,
      [](std::span<const char> data) {
        return ProfileManager::IsGamertagValid(std::string(data.data()));
      });

  ImGui::BeginDisabled(!is_signed_in_);
  ImGui::BeginDisabled(kernel_state_->title_id());
  if (ImGui::ImageButton(
          "###ProfileIcon",
          reinterpret_cast<ImTextureID>(gamercardValues_.icon_texture),
          xe::ui::default_image_icon_size)) {
    SelectNewIcon();
  }
  ImGui::EndDisabled();

  if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
    if (kernel_state_->title_id()) {
      ImGui::SetTooltip(
          "%s", XE_TR("Icon change is disabled when title is running."));
    } else {
      ImGui::SetTooltip(
          "%s",
          XE_TR("Provide a PNG image with a resolution of 64x64. Icon will "
                "refresh after relog."));
    }
  }

  ImGui::TextUnformatted(XE_TR("Gamer Name:"));
  ImGui::SameLine(leftSideTextObjectAlignment);
  ImGui::InputText("###GamerName", gamercardValues_.gamer_name,
                   static_cast<int>(std::size(gamercardValues_.gamer_name)),
                   ImGuiInputTextFlags_ReadOnly);

  ImGui::TextUnformatted(XE_TR("Gamer Motto:"));
  ImGui::SameLine(leftSideTextObjectAlignment);
  ImGui::InputText("###GamerMotto", gamercardValues_.gamer_motto,
                   static_cast<int>(std::size(gamercardValues_.gamer_motto)),
                   ImGuiInputTextFlags_ReadOnly);

  ImGui::TextUnformatted(XE_TR("Gamer Bio:"));
  ImGui::SameLine(leftSideTextObjectAlignment);
  ImGui::InputTextMultiline(
      "###GamerBio", gamercardValues_.gamer_bio,
      static_cast<int>(std::size(gamercardValues_.gamer_bio)), ImVec2(),
      ImGuiInputTextFlags_ReadOnly);

  ImGui::EndDisabled();

  ImGui::TextUnformatted(XE_TR("Language:"));
  ImGui::SameLine(leftSideTextObjectAlignment);
  const auto language_names =
      TranslateItems(XLanguageName, std::size(XLanguageName));
  ImGui::Combo("###Language",
               reinterpret_cast<int*>(&gamercardValues_.language),
               language_names.data(), static_cast<int>(language_names.size()));

  ImGui::TextUnformatted(XE_TR("Country:"));
  ImGui::SameLine(leftSideTextObjectAlignment);
  const auto country_names =
      TranslateItems(XOnlineCountry, std::size(XOnlineCountry));
  ImGui::Combo("###Country", reinterpret_cast<int*>(&gamercardValues_.country),
               country_names.data(), static_cast<int>(country_names.size()));
}

void GamercardUI::DrawOnlineSettings(ImGuiIO& io) {
  ImGui::SeparatorText(XE_TR("Online Profile Settings"));

  if (ImGui::Checkbox(XE_TR("Live Enabled"),
                      &gamercardValues_.is_live_enabled)) {
    // TODO: Add checks to decide if online XUID generation is required
  }

  ImGui::TextUnformatted(XE_TR("Online XUID:"));
  ImGui::SameLine(leftSideTextObjectAlignment);
  ImGui::InputText("###OnlineXUID", gamercardValues_.online_xuid,
                   std::size(gamercardValues_.online_xuid),
                   ImGuiInputTextFlags_ReadOnly);

  ImGui::TextUnformatted(XE_TR("Online Domain:"));
  ImGui::SameLine(leftSideTextObjectAlignment);
  ImGui::InputText("###OnlineDomain", gamercardValues_.online_domain,
                   std::size(gamercardValues_.online_domain),
                   ImGuiInputTextFlags_ReadOnly);

  ImGui::BeginDisabled(!gamercardValues_.is_live_enabled);
  DrawSettingComboBox(
      UserSettingId::XPROFILE_GAMERCARD_ZONE, XE_TR_NOOP("Gamer Zone"),
      XGamerzoneName,
      static_cast<int>(std::size(XGamerzoneName)), leftSideTextObjectAlignment);

  const auto subscription_names =
      TranslateItems(AccountSubscription, std::size(AccountSubscription));
  ImGui::TextUnformatted(XE_TR("Subscription Tier:"));
  ImGui::SameLine(leftSideTextObjectAlignment);
  ImGui::Combo(
      "###Subscription",
      reinterpret_cast<int*>(&gamercardValues_.account_subscription_tier),
      subscription_names.data(),
      static_cast<int>(subscription_names.size()));

  ImGui::EndDisabled();
}

void GamercardUI::DrawGpdSettings(ImGuiIO& io) {
  ImGui::SeparatorText(XE_TR("Game Settings"));

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_DIFFICULTY,
                      XE_TR_NOOP("Difficulty"), GamerDifficultyOptions,
                      static_cast<int>(std::size(GamerDifficultyOptions)),
                      rightSideTextObjectAlignment);

  DrawSettingComboBox(UserSettingId::XPROFILE_OPTION_CONTROLLER_VIBRATION,
                      XE_TR_NOOP("Controller Vibration"),
                      ControllerVibrationOptions,
                      static_cast<int>(std::size(ControllerVibrationOptions)),
                      rightSideTextObjectAlignment);

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_CONTROL_SENSITIVITY,
                      XE_TR_NOOP("Control Sensitivity"),
                      ControlSensitivityOptions,
                      static_cast<int>(std::size(ControlSensitivityOptions)),
                      rightSideTextObjectAlignment);

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_PREFERRED_COLOR_FIRST,
                      XE_TR_NOOP("Favorite Color (First)"),
                      PreferredColorOptions,
                      static_cast<int>(std::size(PreferredColorOptions)),
                      rightSideTextObjectAlignment);

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_PREFERRED_COLOR_SECOND,
                      XE_TR_NOOP("Favorite Color (Second)"),
                      PreferredColorOptions,
                      static_cast<int>(std::size(PreferredColorOptions)),
                      rightSideTextObjectAlignment);

  ImGui::SeparatorText(XE_TR("Action Games Settings"));

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_YAXIS_INVERSION,
                      XE_TR_NOOP("Y-axis Inversion"), YAxisInversionOptions,
                      static_cast<int>(std::size(YAxisInversionOptions)),
                      rightSideTextObjectAlignment);

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_ACTION_AUTO_AIM,
                      XE_TR_NOOP("Auto Aim"), AutoAimOptions,
                      static_cast<int>(std::size(AutoAimOptions)),
                      rightSideTextObjectAlignment);

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_ACTION_AUTO_CENTER,
                      XE_TR_NOOP("Auto Center"), AutoCenterOptions,
                      static_cast<int>(std::size(AutoCenterOptions)),
                      rightSideTextObjectAlignment);

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_ACTION_MOVEMENT_CONTROL,
                      XE_TR_NOOP("Movement Control"), MovementControlOptions,
                      static_cast<int>(std::size(MovementControlOptions)),
                      rightSideTextObjectAlignment);

  ImGui::SeparatorText(XE_TR("Racing Games Settings"));

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_RACE_TRANSMISSION,
                      XE_TR_NOOP("Transmission"), TransmissionOptions,
                      static_cast<int>(std::size(TransmissionOptions)),
                      rightSideTextObjectAlignment);

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_RACE_CAMERA_LOCATION,
                      XE_TR_NOOP("Camera Location"), CameraLocationOptions,
                      static_cast<int>(std::size(CameraLocationOptions)),
                      rightSideTextObjectAlignment);

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_RACE_BRAKE_CONTROL,
                      XE_TR_NOOP("Brake Control"), BrakeControlOptions,
                      static_cast<int>(std::size(BrakeControlOptions)),
                      rightSideTextObjectAlignment);

  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_RACE_ACCELERATOR_CONTROL,
                      XE_TR_NOOP("Accelerator Control"),
                      AcceleratorControlOptions,
                      static_cast<int>(std::size(AcceleratorControlOptions)),
                      rightSideTextObjectAlignment);
  DrawSettingComboBox(UserSettingId::XPROFILE_GAMER_TYPE,
                      XE_TR_NOOP("Gamer Type"), GamerTypeOptions,
                      static_cast<int>(std::size(GamerTypeOptions)),
                      rightSideTextObjectAlignment);
}

void GamercardUI::OnDraw(ImGuiIO& io) {
  const std::string dialog_title =
      fmt::format(fmt::runtime(XE_TR("{}'s Gamercard")),
                  std::string(gamercardOriginalValues_.gamertag)) +
      "###Gamercard";
  if (!has_opened_) {
    ImGui::OpenPopup(dialog_title.c_str());
    has_opened_ = true;
  }

  bool dialog_open = true;
  if (!ImGui::BeginPopupModal(
          dialog_title.c_str(), &dialog_open,
          ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize |
              ImGuiWindowFlags_HorizontalScrollbar)) {
    Close();
    return;
  }

  // Handle keyboard escape or gamepad B/Back to cancel
  if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ShouldCloseFromGamepad()) {
    dialog_open = false;
  }

  if (ImGui::BeginTable("###GamercardTable", 2)) {
    ImGui::TableSetupColumn("###Label", ImGuiTableColumnFlags_WidthFixed,
                            350.0f);

    ImGui::TableNextRow();
    ImGui::TableNextColumn();

    DrawBaseSettings(io);
    DrawOnlineSettings(io);
    ImGui::TableNextColumn();
    DrawGpdSettings(io);

    ImGui::EndTable();
  }

  ImGui::NewLine();

  const bool is_valid_gamertag =
      ProfileManager::IsGamertagValid(std::string(gamercardValues_.gamertag));

  ImGui::BeginDisabled(!is_valid_gamertag);
  if (ImGui::Button(XE_TR("Save"))) {
    SaveProfileIcon();
    SaveSettings();
    SaveAccountData();
    dialog_open = false;
  }
  if (!is_valid_gamertag) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
      ImGui::SetTooltip("%s",
                        XE_TR("Saving disabled! Invalid gamertag provided."));
    }
  }

  ImGui::EndDisabled();

  ImGui::SameLine();

  if (ImGui::Button(XE_TR("Cancel"))) {
    dialog_open = false;
  }

  if (!dialog_open) {
    ImGui::CloseCurrentPopup();
    Close();
    ImGui::EndPopup();
    return;
  }
  ImGui::EndPopup();
}

void GamercardUI::SaveAccountData() {
  const auto account_original =
      *kernel_state()->xam_state()->profile_manager()->GetAccount(xuid_);
  auto account = account_original;

  account.SetCountry(gamercardValues_.country);
  account.SetLanguage(gamercardValues_.language);
  account.SetSubscriptionTier(gamercardValues_.account_subscription_tier);
  account.ToggleLiveFlag(gamercardValues_.is_live_enabled);

  const std::u16string gamertag =
      xe::to_utf16(std::string(gamercardValues_.gamertag));
  string_util::copy_and_swap_truncating(account.gamertag, gamertag,
                                        std::size(account.gamertag));

  if (std::memcmp(&account, &account_original, sizeof(X_XAMACCOUNTINFO)) != 0) {
    kernel_state()->xam_state()->profile_manager()->UpdateAccount(xuid_,
                                                                  &account);
  }
}

void GamercardUI::SaveProfileIcon() {
  if (gamercardValues_.profile_icon == gamercardOriginalValues_.profile_icon) {
    return;
  }

  kernel_state()->xam_state()->user_tracker()->UpdateUserIcon(
      xuid_, {gamercardValues_.profile_icon.data(),
              gamercardValues_.profile_icon.size()});
}

void GamercardUI::SaveSettings() {
  // First check all GPD embedded settings.
  for (const auto& [id, setting] : gamercardValues_.gpd_settings) {
    // No change was made to the setting?
    if (gamercardOriginalValues_.gpd_settings[id] == setting) {
      continue;
    }

    UserSetting updated_setting(id, setting);
    kernel_state()->xam_state()->user_tracker()->UpsertSetting(
        xuid_, kDashboardID, &updated_setting);
  }

  const uint32_t user_index = kernel_state()
                                  ->xam_state()
                                  ->profile_manager()
                                  ->GetUserIndexAssignedToProfile(xuid_);

  if (user_index != XUserIndexAny) {
    // TODO: Fix it to update only changed player
    kernel_state_->BroadcastNotification(
        kXNotificationSystemProfileSettingChanged, 0xF);
  }
}

}  // namespace ui
}  // namespace xam
}  // namespace kernel
}  // namespace xe
