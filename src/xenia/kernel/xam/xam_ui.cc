/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/xam/xam_ui.h"

#include <atomic>
#include <thread>
#include <algorithm>

#include "xenia/app/emulator_window.h"
#include "xenia/base/i18n.h"
#include "xenia/base/png_utils.h"
#include "xenia/base/system.h"
#include "xenia/hid/input_system.h"
#include "xenia/kernel/guest_scheduler.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/title_id_utils.h"
#include "xenia/kernel/util/device_selector_flags.h"
#include "xenia/kernel/util/message_box_args.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/xam/content_manager.h"
#include "xenia/kernel/xam/xam_nui.h"
#include "xenia/kernel/xam/xam_content_device.h"
#include "xenia/kernel/xam/xam_private.h"
#include "xenia/ui/file_picker.h"
#include "xenia/ui/imgui_dialog.h"
#include "xenia/ui/imgui_drawer.h"
#include "xenia/ui/imgui_guest_notification.h"

#include "xenia/kernel/xam/ui/create_profile_ui.h"
#include "xenia/kernel/xam/ui/disc_swap_ui.h"
#include "xenia/kernel/xam/ui/fitness_body_profile_ui.h"
#include "xenia/kernel/xam/ui/game_achievements_ui.h"
#include "xenia/kernel/xam/ui/kinect_tuner_ui.h"
#include "xenia/kernel/xam/ui/gamercard_ui.h"
#include "xenia/kernel/xam/ui/passcode_ui.h"
#include "xenia/kernel/xam/ui/signin_ui.h"
#include "xenia/kernel/xam/ui/title_info_ui.h"

DEFINE_bool(storage_selection_dialog, false,
            "Show storage device selection dialog when the game requests it.",
            "UI");

DECLARE_int32(license_mask);

constexpr std::chrono::milliseconds kUIDelayMillis(200);

DEFINE_bool(kinect_auto_signin, true,
            "Let the Kinect sign-in screen (XamShowNuiSigninUI) keep the profile "
            "already signed in instead of asking, as the console does for the "
            "engaged player.",
            "Kinect");

namespace xe {
namespace kernel {
namespace xam {
// TODO(gibbed): This is all one giant WIP that seems to work better than the
// previous immediate synchronous completion of dialogs.
//
// The deferred execution of dialog handling is done in such a way that there is
// a pre-, peri- (completion), and post- callback steps.
//
// pre();
// result = completion();
// CompleteOverlapped(result);
// post();
//
// There are games that are batshit insane enough to wait for the X_OVERLAPPED
// to be completed (ie not X_ERROR_PENDING) before creating a listener to
// receive a notification, which is why we have distinct pre- and post- steps.
//
// We deliberately delay the XN_SYS_UI = false notification to give games time
// to create a listener (if they're insane enough do this).
template <typename T>
X_RESULT xeXamDispatchDialog(T* dialog,
                             std::function<X_RESULT(T*)> close_callback,
                             uint32_t overlapped) {
  auto pre = []() {
    kernel_state()->BroadcastNotification(kXNotificationSystemUI, true);
  };
  auto run = [dialog, close_callback]() -> X_RESULT {
    // Stays a failure when the dialog never shows.
    X_RESULT result = X_ERROR_FUNCTION_FAILED;
    dialog->set_close_callback([&dialog, &result, &close_callback]() {
      result = close_callback(dialog);
    });
    xe::threading::Fence fence;
    xe::ui::WindowedAppContext& app_context =
        kernel_state()->emulator()->display_window()->app_context();
    if (app_context.CallInUIThreadSynchronous(
            [&dialog, &fence]() { dialog->Then(&fence); })) {
      GuestScheduler::WaitOnFence(fence);
      kernel_state()->xam_state()->is_xam_dialog_present_.store(false);
    } else {
      delete dialog;
      kernel_state()->xam_state()->is_xam_dialog_present_.store(false);
    }
    // dialog should be deleted at this point!
    return result;
  };
  auto post = []() {
    std::jthread t([] {
      xe::threading::Sleep(kUIDelayMillis);
      kernel_state()->BroadcastNotification(kXNotificationSystemUI, false);
    });
    t.detach();
  };
  if (!overlapped) {
    pre();
    auto result = run();
    post();
    return result;
  } else {
    kernel_state()->CompleteOverlappedDeferred(run, overlapped, pre, post);
    return X_ERROR_IO_PENDING;
  }
}

template <typename T>
X_RESULT xeXamDispatchDialogEx(
    T* dialog, std::function<X_RESULT(T*, uint32_t&, uint32_t&)> close_callback,
    uint32_t overlapped) {
  auto pre = []() {
    kernel_state()->BroadcastNotification(kXNotificationSystemUI, true);
  };
  auto run = [dialog, close_callback](uint32_t& extended_error,
                                      uint32_t& length) -> X_RESULT {
    auto display_window = kernel_state()->emulator()->display_window();
    X_RESULT result;
    dialog->set_close_callback(
        [&dialog, &result, &extended_error, &length, &close_callback]() {
          result = close_callback(dialog, extended_error, length);
        });
    xe::threading::Fence fence;
    if (display_window->app_context().CallInUIThreadSynchronous(
            [&dialog, &fence]() { dialog->Then(&fence); })) {
      GuestScheduler::WaitOnFence(fence);
      kernel_state()->xam_state()->is_xam_dialog_present_.store(false);
    } else {
      delete dialog;
      kernel_state()->xam_state()->is_xam_dialog_present_.store(false);
    }
    // dialog should be deleted at this point!
    return result;
  };
  auto post = []() {
    xe::threading::Sleep(kUIDelayMillis);
    kernel_state()->BroadcastNotification(kXNotificationSystemUI, false);
  };
  if (!overlapped) {
    pre();
    uint32_t extended_error, length;
    auto result = run(extended_error, length);
    post();
    // TODO(gibbed): do something with extended_error/length?
    return result;
  } else {
    kernel_state()->CompleteOverlappedDeferredEx(run, overlapped, pre, post);
    return X_ERROR_IO_PENDING;
  }
}

X_RESULT xeXamDispatchWithoutDialog(std::function<X_RESULT()> run_callback,
                                    uint32_t overlapped) {
  auto pre = []() {
    kernel_state()->BroadcastNotification(kXNotificationSystemUI, true);
    xe::threading::Sleep(std::chrono::milliseconds(25));
  };
  auto post = []() {
    std::jthread t([]() {
      xe::threading::Sleep(kUIDelayMillis);
      kernel_state()->BroadcastNotification(kXNotificationSystemUI, false);
    });

    t.detach();
  };
  if (!overlapped) {
    pre();
    auto result = run_callback();
    post();
    return result;
  } else {
    kernel_state()->CompleteOverlappedDeferred(run_callback, overlapped, pre,
                                               post);
    return X_ERROR_IO_PENDING;
  }
}

template <typename T>
X_RESULT xeXamDispatchDialogAsync(T* dialog,
                                  std::function<void(T*)> close_callback) {
  kernel_state()->BroadcastNotification(kXNotificationSystemUI, true);
  // Important to pass captured vars by value here since we return from this
  // without waiting for the dialog to close so the original local vars will be
  // destroyed.
  dialog->set_close_callback([dialog, close_callback]() {
    close_callback(dialog);

    kernel_state()->xam_state()->is_xam_dialog_present_.store(false);

    auto run = []() -> void {
      xe::threading::Sleep(kUIDelayMillis);
      kernel_state()->BroadcastNotification(kXNotificationSystemUI, false);
    };

    std::thread thread(run);
    thread.detach();
  });

  return X_ERROR_SUCCESS;
}

void MessageBoxDialog::OnDraw(ImGuiIO& io) {
  if (!has_opened_) {
    ImGui::OpenPopup(title_.c_str());
    has_opened_ = true;
  }
  if (ImGui::BeginPopupModal(title_.c_str(), nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    // Handle keyboard escape or gamepad B/Back to cancel
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ShouldCloseFromGamepad()) {
      chosen_button_ = default_button_;
      ImGui::CloseCurrentPopup();
      Close();
    }

    if (description_.size()) {
      ImGui::Text("%s", description_.c_str());
    }

    // Buttons - ImGui handles navigation, A button activates via ImGui
    for (size_t i = 0; i < buttons_.size(); ++i) {
      if (ImGui::Button(buttons_[i].c_str())) {
        chosen_button_ = static_cast<uint32_t>(i);
        ImGui::CloseCurrentPopup();
        Close();
      }
      // Set default focus on the default button
      if (i == default_button_) {
        ImGui::SetItemDefaultFocus();
      }
      ImGui::SameLine();
    }
    ImGui::Spacing();
    ImGui::Spacing();
    ImGui::EndPopup();
  } else {
    Close();
  }
}

void KeyboardInputDialog::OnDraw(ImGuiIO& io) {
  if (!has_opened_) {
    ImGui::OpenPopup(title_.c_str());
    has_opened_ = true;
  }

  // Center the window on screen
  ImVec2 center = ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
  ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  // Size constraints leave an auto-resize popup a pixel short of its contents
  ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30.0f, 0.0f),
                           ImGuiCond_Always);

  // Style like Xbox - white background, black text, Xbox green highlights
  const ImVec4 xbox_green(0.063f, 0.486f, 0.063f, 1.0f);
  ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_TitleBg, xbox_green);
  ImGui::PushStyleColor(ImGuiCol_TitleBgActive, xbox_green);
  ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.9f, 0.9f, 0.9f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, xbox_green);
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, xbox_green);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.95f, 0.95f, 0.95f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,
                        ImVec4(0.9f, 0.9f, 0.9f, 1.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 16));

  if (ImGui::BeginPopupModal(title_.c_str(), nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    // Handle keyboard escape or gamepad B/Back to cancel
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ShouldCloseFromGamepad()) {
      text_ = "";
      cancelled_ = true;
      ImGui::CloseCurrentPopup();
      Close();
    }

    if (description_.size()) {
      ImGui::TextWrapped("%s", description_.c_str());
    }

    ImGui::PushID("input_text");
    // Set focus to InputText on first frame
    if (!focus_set_) {
      ImGui::SetKeyboardFocusHere();
      focus_set_ = true;
    }
    bool input_submitted =
        ImGui::InputText("##body", text_buffer_.data(), text_buffer_.size(),
                         ImGuiInputTextFlags_EnterReturnsTrue);
    // Context menu for paste functionality
    if (ImGui::BeginPopupContextItem("input_context_menu")) {
      if (ImGui::MenuItem(XE_TR("Paste"))) {
        if (ImGui::GetClipboardText() != nullptr) {
          std::string clipboard_text = ImGui::GetClipboardText();
          xe::string_util::copy_truncating(text_buffer_.data(), clipboard_text,
                                           text_buffer_.size());
        }
      }
      ImGui::EndPopup();
    }
    ImGui::PopID();

    if (input_submitted) {
      text_ = std::string(text_buffer_.data(), text_buffer_.size());
      cancelled_ = false;
      ImGui::CloseCurrentPopup();
      Close();
    }

    // OK button
    if (ImGui::Button(XE_TR("OK"))) {
      text_ = std::string(text_buffer_.data(), text_buffer_.size());
      cancelled_ = false;
      ImGui::CloseCurrentPopup();
      Close();
    }
    ImGui::SetItemDefaultFocus();

    ImGui::SameLine();

    // Cancel button
    if (ImGui::Button(XE_TR("Cancel"))) {
      text_ = "";
      cancelled_ = true;
      ImGui::CloseCurrentPopup();
      Close();
    }
    ImGui::Spacing();
    ImGui::EndPopup();
  } else {
    Close();
  }

  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor(10);
}

static dword_result_t XamShowMessageBoxUi(
    dword_t user_index, lpu16string_t title_ptr, lpu16string_t text_ptr,
    dword_t button_count, lpdword_t button_ptrs, dword_t active_button,
    dword_t flags, pointer_t<MESSAGEBOX_RESULT> result_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped) {
  if (!util::MessageBoxArgsValid(user_index, button_count, active_button,
                                 flags, result_ptr)) {
    if (overlapped) {
      overlapped->extended_error = X_ERROR_INVALID_PARAMETER;
    }
    return X_ERROR_INVALID_PARAMETER;
  }
  std::string title = title_ptr ? xe::to_utf8(title_ptr.value()) : "";
  std::string text = text_ptr ? xe::to_utf8(text_ptr.value()) : "";

  std::vector<std::string> buttons;
  for (uint32_t i = 0; i < button_count; ++i) {
    uint32_t button_ptr = button_ptrs[i];
    auto button = xe::load_and_swap<std::u16string>(
        kernel_state()->memory()->TranslateVirtual(button_ptr));

    if (!button.empty()) {
      buttons.push_back(xe::to_utf8(button));
    }
  }

  if (buttons.empty()) {
    buttons.push_back(XE_TR("OK"));
  }

  X_RESULT result;
  switch (flags & 0xF) {
    case XMBox_NOICON: {
    } break;
    case XMBox_ERRORICON: {
    } break;
    case XMBox_WARNINGICON: {
    } break;
    case XMBox_ALERTICON: {
    } break;
  }

  if (kernel_state()->xam_state()->IsUIActive()) {
    return X_ERROR_ACCESS_DENIED;
  }

  kernel_state()->xam_state()->is_xam_dialog_present_.store(true);

  const Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();
  xe::hid::InputSystem* input_system = emulator->input_system();

  if (flags & XMBox_PASSCODEMODE || flags & XMBox_VERIFYPASSCODEMODE) {
    auto close = [result_ptr,
                  active_button](ui::ProfilePasscodeUI* dialog) -> X_RESULT {
      if (dialog->SelectedSignedIn()) {
        // Logged in
        return X_ERROR_SUCCESS;
      } else {
        return X_ERROR_FUNCTION_FAILED;
      }
    };

    result = xeXamDispatchDialog<ui::ProfilePasscodeUI>(
        new ui::ProfilePasscodeUI(imgui_drawer, title, text, result_ptr), close,
        overlapped);
  } else {
    auto close = [result_ptr](MessageBoxDialog* dialog) -> X_RESULT {
      result_ptr->ButtonPressed = dialog->chosen_button();
      kernel_state()->xam_state()->is_xam_dialog_present_.store(false);
      return X_ERROR_SUCCESS;
    };

    result = xeXamDispatchDialog<MessageBoxDialog>(
        new MessageBoxDialog(imgui_drawer, input_system, title, text, buttons,
                             static_cast<uint32_t>(active_button)),
        close, overlapped);
  }

  return result;
}

dword_result_t XamIsUIActive_entry() {
  return kernel_state()->xam_state()->IsUIActive();
}
DECLARE_XAM_EXPORT2(XamIsUIActive, kUI, kImplemented, kHighFrequency);

// https://www.se7ensins.com/forums/threads/working-xshowmessageboxui.844116/
dword_result_t XamShowMessageBoxUI_entry(
    dword_t user_index, lpu16string_t title_ptr, lpu16string_t text_ptr,
    dword_t button_count, lpdword_t button_ptrs, dword_t active_button,
    dword_t flags, pointer_t<MESSAGEBOX_RESULT> result_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped) {
  return XamShowMessageBoxUi(user_index, title_ptr, text_ptr, button_count,
                             button_ptrs, active_button, flags, result_ptr,
                             overlapped);
}
DECLARE_XAM_EXPORT1(XamShowMessageBoxUI, kUI, kImplemented);

dword_result_t XamShowMessageBoxUIEx_entry(
    dword_t user_index, lpu16string_t title_ptr, lpu16string_t text_ptr,
    dword_t button_count, lpdword_t button_ptrs, dword_t active_button,
    dword_t flags, dword_t unknown_unused,
    pointer_t<MESSAGEBOX_RESULT> result_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped) {
  return XamShowMessageBoxUi(user_index, title_ptr, text_ptr, button_count,
                             button_ptrs, active_button, flags, result_ptr,
                             overlapped);
}
DECLARE_XAM_EXPORT1(XamShowMessageBoxUIEx, kUI, kImplemented);

// XamShowMessageBoxUI with the tracking ID of a Kinect skeleton first.
// TODO(knuckleslee): Selecting the buttons with Kinect is not supported.
dword_result_t XamShowNuiMessageBoxUI_entry(
    dword_t tracking_id, dword_t user_index, lpu16string_t title_ptr,
    lpu16string_t text_ptr, dword_t button_count, lpdword_t button_ptrs,
    dword_t active_button, dword_t flags,
    pointer_t<MESSAGEBOX_RESULT> result_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  return XamShowMessageBoxUi(user_index, title_ptr, text_ptr, button_count,
                             button_ptrs, active_button, flags | 0x2000,
                             result_ptr, overlapped);
}
DECLARE_XAM_EXPORT1(XamShowNuiMessageBoxUI, kUI, kSketchy);

dword_result_t XNotifyQueueUI_entry(dword_t exnq, dword_t dwUserIndex,
                                    qword_t qwAreas,
                                    lpu16string_t displayText_ptr,
                                    lpvoid_t contextData) {
  std::string displayText = "";
  const uint8_t position_id = static_cast<uint8_t>(qwAreas);

  if (displayText_ptr) {
    displayText = xe::to_utf8(displayText_ptr.value());
  }

  XELOGI("XNotifyQueueUI: {}", displayText);

  const Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();

  new xe::ui::XNotifyWindow(imgui_drawer, "", displayText, dwUserIndex,
                            position_id);

  // XNotifyQueueUI -> XNotifyQueueUIEx -> XMsgProcessRequest ->
  // XMsgStartIORequestEx & XMsgInProcessCall
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XNotifyQueueUI, kUI, kSketchy);

// https://www.se7ensins.com/forums/threads/release-how-to-use-xshowkeyboardui-release.906568/
dword_result_t XamShowKeyboardUI_entry(
    dword_t user_index, dword_t flags, lpu16string_t default_text,
    lpu16string_t title, lpu16string_t description, lpu16string_t buffer,
    dword_t buffer_length, pointer_t<XAM_OVERLAPPED> overlapped) {
  if (!buffer) {
    return X_ERROR_INVALID_PARAMETER;
  }

  assert_not_null(overlapped);

  auto close = [buffer, buffer_length](KeyboardInputDialog* dialog,
                                       uint32_t& extended_error,
                                       uint32_t& length) -> X_RESULT {
    if (dialog->cancelled()) {
      extended_error = X_ERROR_CANCELLED;
      length = 0;
      return X_ERROR_SUCCESS;
    } else {
      // Zero the output buffer.
      auto text = xe::to_utf16(dialog->text());
      string_util::copy_and_swap_truncating(buffer, text, buffer_length);
      extended_error = X_ERROR_SUCCESS;
      length = 0;
      return X_ERROR_SUCCESS;
    }
  };

  if (kernel_state()->xam_state()->IsUIActive()) {
    return X_ERROR_ACCESS_DENIED;
  }

  kernel_state()->xam_state()->is_xam_dialog_present_.store(true);

  const Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();
  xe::hid::InputSystem* input_system = emulator->input_system();

  std::string title_str = title ? xe::to_utf8(title.value()) : "";
  std::string desc_str = description ? xe::to_utf8(description.value()) : "";
  std::string def_text_str =
      default_text ? xe::to_utf8(default_text.value()) : "";

  // If no default text provided, use the user's gamertag
  if (def_text_str.empty()) {
    auto profile_manager = kernel_state()->xam_state()->profile_manager();
    if (profile_manager) {
      // Try the specified user_index first, fall back to slot 0
      auto profile =
          profile_manager->GetProfile(static_cast<uint8_t>(user_index));
      if (!profile) {
        profile = profile_manager->GetProfile(static_cast<uint8_t>(0));
      }
      if (profile) {
        def_text_str = profile->name();
      }
    }
  }

  return xeXamDispatchDialogEx<KeyboardInputDialog>(
      new KeyboardInputDialog(imgui_drawer, input_system, title_str, desc_str,
                              def_text_str, buffer_length),
      close, overlapped);
}
DECLARE_XAM_EXPORT1(XamShowKeyboardUI, kUI, kImplemented);

dword_result_t XamShowDeviceSelectorUI_entry(
    dword_t user_index, dword_t content_type, dword_t content_flags,
    qword_t total_requested, lpdword_t device_id_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped) {
  if (!overlapped) {
    return X_ERROR_INVALID_PARAMETER;
  }

  if ((user_index >= XUserMaxUserCount && user_index != XUserIndexAny) ||
      !util::DeviceSelectorFlagsValid(content_flags) || !device_id_ptr) {
    XOverlappedSetExtendedError(overlapped, X_ERROR_INVALID_PARAMETER);
    return X_ERROR_INVALID_PARAMETER;
  }

  std::vector<const DummyDeviceInfo*> devices = ListStorageDevices();

  if (!cvars::storage_selection_dialog) {
    // Default to the first storage device (HDD).
    return xeXamDispatchWithoutDialog(
        [device_id_ptr, devices]() -> X_RESULT {
          if (devices.empty()) {
            return X_ERROR_CANCELLED;
          }

          const DummyDeviceInfo* device_info = devices.front();
          *device_id_ptr = static_cast<uint32_t>(device_info->device_id);
          return X_ERROR_SUCCESS;
        },
        overlapped);
  }

  auto close = [device_id_ptr, devices](MessageBoxDialog* dialog) -> X_RESULT {
    uint32_t button = dialog->chosen_button();
    if (button >= devices.size()) {
      return X_ERROR_CANCELLED;
    }

    const DummyDeviceInfo* device_info = devices.at(button);
    *device_id_ptr = static_cast<uint32_t>(device_info->device_id);
    return X_ERROR_SUCCESS;
  };

  if (kernel_state()->xam_state()->IsUIActive()) {
    return X_ERROR_ACCESS_DENIED;
  }

  kernel_state()->xam_state()->is_xam_dialog_present_.store(true);

  std::string title = XE_TR("Select storage device");
  std::string desc = "";

  cxxopts::OptionNames buttons;
  for (auto& device_info : devices) {
    buttons.push_back(to_utf8(device_info->name));
  }
  buttons.push_back(XE_TR("Cancel"));

  const Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();
  xe::hid::InputSystem* input_system = emulator->input_system();
  return xeXamDispatchDialog<MessageBoxDialog>(
      new MessageBoxDialog(imgui_drawer, input_system, title, desc, buttons, 0),
      close, overlapped);
}
DECLARE_XAM_EXPORT1(XamShowDeviceSelectorUI, kUI, kImplemented);

// xam 17559, 0x816C3A88: se outra tela do guia está aberta devolve 5; senão
// manda ao app 0xFE a mensagem 0x21024 (registro de palavra do
// reconhecimento de voz, não lida) com o argumento e devolve 0 no sucesso.
// Não há tela aqui: o argumento é ignorado e a chamada tem sucesso.
dword_result_t XamShowWordRegisterUI_entry(dword_t unk) {
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamShowWordRegisterUI, kUI, kSketchy);

// XamShowDeviceSelectorUI with the tracking ID of a Kinect skeleton first.
dword_result_t XamShowNuiDeviceSelectorUI_entry(
    dword_t tracking_id, dword_t user_index, dword_t content_type,
    dword_t content_flags, qword_t total_requested, lpdword_t device_id_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  return XamShowDeviceSelectorUI_entry(user_index, content_type, content_flags,
                                       total_requested, device_id_ptr,
                                       overlapped);
}
DECLARE_XAM_EXPORT1(XamShowNuiDeviceSelectorUI, kUI, kSketchy);

// Marked for the catalog here, translated when shown.
const char kDiscReadErrorTitle[] = XE_TR_NOOP("Disc Read Error");
const char kDiscReadErrorDescription[] = XE_TR_NOOP(
    "There's been an issue reading content from the game disc.\nThis is "
    "likely caused by bad or unimplemented file IO calls.");

void XamShowDirtyDiscErrorUI_entry(dword_t user_index,
                                   const ppc_context_t& context) {
  XELOGE("XamShowDirtyDiscErrorUI: title reported a disc read error, lr {:08X}",
         uint32_t(context->lr));

  const Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();
  xe::hid::InputSystem* input_system = emulator->input_system();
  xeXamDispatchDialog<MessageBoxDialog>(
      new MessageBoxDialog(imgui_drawer, input_system,
                           XE_TR(kDiscReadErrorTitle),
                           XE_TR(kDiscReadErrorDescription), {XE_TR("OK")},
                           0),
      [](MessageBoxDialog*) -> X_RESULT { return X_ERROR_SUCCESS; }, 0);
  // Does not return.
  kernel_state()->ExitToDashboard();
}
DECLARE_XAM_EXPORT1(XamShowDirtyDiscErrorUI, kUI, kImplemented);

dword_result_t XamShowNuiDirtyDiscErrorUI_entry(dword_t tracking_id) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  // XamShowAndWaitForMessageBoxEx, same as XamShowDirtyDiscErrorUI except flag
  // = 0x2001, user index always set to XUserIndexAny
  const Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();
  xe::hid::InputSystem* input_system = emulator->input_system();
  xeXamDispatchDialog<MessageBoxDialog>(
      new MessageBoxDialog(imgui_drawer, input_system,
                           XE_TR(kDiscReadErrorTitle),
                           XE_TR(kDiscReadErrorDescription), {XE_TR("OK")},
                           0),
      [](MessageBoxDialog*) -> X_RESULT { return X_ERROR_SUCCESS; }, 0);
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamShowNuiDirtyDiscErrorUI, kUI, kStub);

dword_result_t XamShowPartyUI_entry(dword_t user_index) {
  return X_ERROR_FUNCTION_FAILED;
}
DECLARE_XAM_EXPORT1(XamShowPartyUI, kUI, kStub);

dword_result_t XamShowCommunitySessionsUI_entry(dword_t user_index,
                                                dword_t social_sessions_flags) {
  return X_ERROR_FUNCTION_FAILED;
}
DECLARE_XAM_EXPORT1(XamShowCommunitySessionsUI, kUI, kStub);

// The Guide's voice mail and the game voice channel screens: ten Kinect
// titles import them for Live voice messages (Doodle Jump, Sesame Street,
// Crashed Ice, ...); nothing of the sort exists here.
dword_result_t XamShowVoiceMailUI_entry(dword_t user_index) {
  return X_ERROR_FUNCTION_FAILED;
}
DECLARE_XAM_EXPORT1(XamShowVoiceMailUI, kUI, kStub);

dword_result_t XamShowGameVoiceChannelUI_entry() {
  return X_ERROR_FUNCTION_FAILED;
}
DECLARE_XAM_EXPORT1(XamShowGameVoiceChannelUI, kUI, kStub);

// https://gitlab.com/GlitchyScripts/xlivelessness/-/blob/master/xlivelessness/xlive/xdefs.hpp?ref_type=heads#L1235
dword_result_t XamShowMarketplaceUIEx_entry(dword_t user_index, dword_t ui_type,
                                            qword_t offer_id,
                                            dword_t offer_type,
                                            dword_t content_category,
                                            unknown_t unk6, unknown_t unk7,
                                            dword_t title_id) {
  // ui_type:
  // 0 - view all content for the current title
  // 1 - view content specified by offer id
  // offer_types:
  // filter for content list, usually just -1
  // content_category:
  // filter on item types for games (e.g. cars, maps, weapons, etc)
  if (user_index >= XUserMaxUserCount || ui_type >= MaxEntrypoint) {
    return X_ERROR_INVALID_PARAMETER;
  }

  if (!kernel_state()->xam_state()->IsUserSignedIn(user_index)) {
    return X_ERROR_NO_SUCH_USER;
  }

  if (kernel_state()->xam_state()->IsUIActive()) {
    return X_ERROR_ACCESS_DENIED;
  }

  kernel_state()->xam_state()->is_xam_dialog_present_.store(true);

  bool is_xbla_unlock_offer =
      (offer_id == ((uint64_t(kernel_state()->title_id()) << 32) | 1ull));

  auto close = [ui_type,
                is_xbla_unlock_offer](MessageBoxDialog* dialog) -> void {
    if (ui_type == 1 && is_xbla_unlock_offer) {
      uint32_t button = dialog->chosen_button();
      if (button == 0) {
        cvars::license_mask = 1;

        kernel_state()->BroadcastNotification(
            kXNotificationLiveContentInstalled, 0);
      }
    }
  };

  std::string title = "Xbox Marketplace";
  std::string desc = "";
  cxxopts::OptionNames buttons;

  switch (ui_type) {
    case X_MARKETPLACE_ENTRYPOINT::ContentList:
      desc = XE_TR(
          "Game requested to open marketplace page with all content for the "
          "current title ID.");
      break;
    case X_MARKETPLACE_ENTRYPOINT::ContentItem:
      desc = fmt::format(
          fmt::runtime(XE_TR("Game requested to open marketplace page for "
                             "offer ID 0x{:016X}.")),
          static_cast<uint64_t>(offer_id));
      break;
    case X_MARKETPLACE_ENTRYPOINT::MembershipList:
      desc = XE_TR(
          "Game requested to open marketplace page with all Xbox Live "
          "memberships.");
      break;
    case X_MARKETPLACE_ENTRYPOINT::MembershipItem:
      desc = fmt::format(
          fmt::runtime(
              XE_TR("Game requested to open marketplace page for an Xbox Live "
                    "membership offer 0x{:016X}.")),
          static_cast<uint64_t>(offer_id));
      break;
    case X_MARKETPLACE_ENTRYPOINT::ContentList_Background:
      // Used when accessing microsoft points
      desc = fmt::format(
          fmt::runtime(XE_TR(
              "Xbox Marketplace requested access to Microsoft Points offer "
              "page 0x{:016X}.")),
          static_cast<uint64_t>(offer_id));
      break;
    case X_MARKETPLACE_ENTRYPOINT::ContentItem_Background:
      // Used when accessing credit card information and calls
      // XamShowCreditCardUI
      desc = fmt::format(
          fmt::runtime(XE_TR(
              "Xbox Marketplace requested access to credit card information "
              "page 0x{:016X}.")),
          static_cast<uint64_t>(offer_id));
      break;
    case X_MARKETPLACE_ENTRYPOINT::ForcedNameChangeV1:
      // Used by XamShowForcedNameChangeUI v1888
      desc = XE_TR("Changing gamertag currently not implemented.");
      break;
    case X_MARKETPLACE_ENTRYPOINT::ForcedNameChangeV2:
      // Used by XamShowForcedNameChangeUI NXE and up
      desc = XE_TR("Changing gamertag currently not implemented.");
      break;
    case X_MARKETPLACE_ENTRYPOINT::GamerTagPurchase:
      // Used by dashboard when selecting change gamertag in profile menu
      desc = XE_TR("Changing gamertag currently not implemented.");
      break;
    case X_MARKETPLACE_ENTRYPOINT::ActiveDownloads:
      // Used in profile tabs when clicking active downloads
      desc = XE_TR(
          "There are no current plans to download files from Xbox "
          "Marketplace.");
      break;
    default:
      desc = fmt::format(fmt::runtime(XE_TR("Unknown marketplace op {:d}")),
                         static_cast<uint32_t>(ui_type));
      break;
  }

  desc += "\n";
  desc += XE_TR(
      "Note that since Xenia cannot access Xbox Marketplace, any DLC must be "
      "installed manually using File -> Install Content.");

  switch (ui_type) {
    case X_MARKETPLACE_ENTRYPOINT::ContentList:
    default:
      buttons.push_back(XE_TR("OK"));
      break;
    case X_MARKETPLACE_ENTRYPOINT::ContentItem:
      if (is_xbla_unlock_offer) {
        desc += "\n\n";
        desc += XE_TR(
            "To start trial games in full mode, set license_mask to 1 in "
            "Xenia config file.\n\nDo you wish to change license_mask to 1 for "
            "*this session*?");
        buttons.push_back(XE_TR("Yes"));
        buttons.push_back(XE_TR("No"));
      } else {
        buttons.push_back(XE_TR("OK"));
      }
      break;
  }

  const Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();
  xe::hid::InputSystem* input_system = emulator->input_system();
  return xeXamDispatchDialogAsync<MessageBoxDialog>(
      new MessageBoxDialog(imgui_drawer, input_system, title, desc, buttons, 0),
      close);
}
DECLARE_XAM_EXPORT1(XamShowMarketplaceUIEx, kUI, kSketchy);

dword_result_t XamShowMarketplaceUI_entry(dword_t user_index, dword_t ui_type,
                                          qword_t offer_id, dword_t offer_type,
                                          dword_t content_category,
                                          dword_t title_id) {
  return XamShowMarketplaceUIEx_entry(user_index, ui_type, offer_id, offer_type,
                                      content_category, 0, 0, title_id);
}
DECLARE_XAM_EXPORT1(XamShowMarketplaceUI, kUI, kSketchy);

// xam 17559 (0x816C4E58) takes 8 arguments: the title's
// XShowMarketplaceDownloadItemsUI passes 0 in r7, the HRESULT pointer in r8,
// the overlapped in r9 and 0 in r10 (Dance Central 3, near 0x82C64A30).
dword_result_t XamShowMarketplaceDownloadItemsUI_entry(
    dword_t user_index, dword_t ui_type, lpqword_t offers, dword_t num_offers,
    dword_t reserved, lpdword_t hresult_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped, dword_t reserved2) {
  if (user_index >= XUserMaxUserCount || !offers || !num_offers ||
      num_offers > 6) {
    return X_ERROR_INVALID_PARAMETER;
  }

  if (!kernel_state()->xam_state()->IsUserSignedIn(user_index)) {
    if (overlapped) {
      kernel_state()->CompleteOverlappedImmediate(overlapped,
                                                  X_ERROR_NO_SUCH_USER);
      return X_ERROR_IO_PENDING;
    }
    return X_ERROR_NO_SUCH_USER;
  }

  if (kernel_state()->xam_state()->IsUIActive()) {
    return X_ERROR_ACCESS_DENIED;
  }

  kernel_state()->xam_state()->is_xam_dialog_present_.store(true);

  auto close = [hresult_ptr](MessageBoxDialog* dialog) -> X_RESULT {
    if (hresult_ptr) {
      // TODO
      *hresult_ptr = X_E_SUCCESS;
    }
    return X_ERROR_SUCCESS;
  };

  std::string title = "Xbox Marketplace";
  std::string desc = "";
  cxxopts::OptionNames buttons = {XE_TR("OK")};

  switch (ui_type) {
    case X_MARKETPLACE_DOWNLOAD_ITEMS_ENTRYPOINTS::FREEITEMS:
      desc = XE_TR(
          "Game requested to open download page for the following free offer "
          "IDs:");
      break;
    case X_MARKETPLACE_DOWNLOAD_ITEMS_ENTRYPOINTS::PAIDITEMS:
      desc = XE_TR(
          "Game requested to open download page for the following offer IDs:");
      break;
    default:
      return X_ERROR_INVALID_PARAMETER;
  }

  for (uint32_t i = 0; i < num_offers; i++) {
    desc += fmt::format("\n0x{:16X}", offers[i].get());
  }

  desc += "\n\n";
  desc += XE_TR(
      "Note that since Xenia cannot access Xbox Marketplace, any DLC must be "
      "installed manually using File -> Install Content.");

  const Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();
  xe::hid::InputSystem* input_system = emulator->input_system();
  return xeXamDispatchDialog<MessageBoxDialog>(
      new MessageBoxDialog(imgui_drawer, input_system, title, desc, buttons, 0),
      close, overlapped);
}
DECLARE_XAM_EXPORT1(XamShowMarketplaceDownloadItemsUI, kUI, kSketchy);

dword_result_t XamShowGoldUpgradeUI_entry(dword_t user_index, dword_t unk,
                                          dword_t title_id) {
  return X_ERROR_FUNCTION_FAILED;
}
DECLARE_XAM_EXPORT1(XamShowGoldUpgradeUI, kUI, kStub);

dword_result_t XamShowMultiplayerUpgradeUI_entry(dword_t user_index) {
  return XamShowGoldUpgradeUI_entry(user_index, 6,
                                    kernel_state()->emulator()->title_id());
}
DECLARE_XAM_EXPORT1(XamShowMultiplayerUpgradeUI, kUI, kImplemented);

dword_result_t XamShowForcedNameChangeUI_entry(dword_t user_index) {
  return XamShowMarketplaceUIEx_entry(
      user_index, X_MARKETPLACE_ENTRYPOINT::ForcedNameChangeV2, 0, 0xffffffff,
      0, 0, 0, 0);
}
DECLARE_XAM_EXPORT1(XamShowForcedNameChangeUI, kUI, kImplemented);

bool xeDrawProfileContent(xe::ui::ImGuiDrawer* imgui_drawer,
                          const uint64_t xuid, const uint8_t user_index,
                          const X_XAMACCOUNTINFO* account,
                          const xe::ui::ImmediateTexture* profile_icon,
                          std::function<bool()> context_menu,
                          std::function<void()> on_profile_change,
                          uint64_t* selected_xuid) {
  const ImVec2 start_position = ImGui::GetCursorPos();

  // Calculate the size for the selectable based on icon + text
  const float text_height = ImGui::GetTextLineHeight() * 3;  // 3 lines of text
  const ImVec2 content_size =
      ImVec2(ImGui::GetContentRegionAvail().x,
             std::max(xe::ui::default_image_icon_size.y, text_height));

  // Draw selectable first as background
  bool clicked = false;
  if (xuid && selected_xuid) {
    if (ImGui::Selectable("##Selectable", *selected_xuid == xuid,
                          ImGuiSelectableFlags_SpanAllColumns |
                              ImGuiSelectableFlags_AllowOverlap,
                          content_size)) {
      *selected_xuid = xuid;
      clicked = true;
    }
    // Update selection when focus moves to this item
    if (ImGui::IsItemFocused()) {
      *selected_xuid = xuid;
    }
    // Reset cursor to draw content on top
    ImGui::SetCursorPos(start_position);
  }

  // Draw content on top of selectable
  ImGui::BeginGroup();
  {
    if (profile_icon) {
      ImGui::Image(reinterpret_cast<ImTextureID>(profile_icon),
                   xe::ui::default_image_icon_size);
    } else {
      if (user_index < XUserMaxUserCount) {
        const auto icon = imgui_drawer->GetNotificationIcon(user_index);
        ImGui::Image(reinterpret_cast<ImTextureID>(icon),
                     xe::ui::default_image_icon_size);
      } else {
        ImGui::Dummy(xe::ui::default_image_icon_size);
      }
    }

    ImGui::SameLine();

    ImGui::BeginGroup();
    {
      ImGui::TextUnformatted(
          (fmt::format(fmt::runtime(XE_TR("User: {}")),
                       account->GetGamertagString()) +
           "\n")
              .c_str());
      ImGui::TextUnformatted(fmt::format("XUID: {:016X}  \n", xuid).c_str());
      if (user_index != XUserIndexAny) {
        ImGui::TextUnformatted(
            (fmt::format(fmt::runtime(XE_TR("Assigned to slot: {}")),
                         user_index + 1) +
             "\n")
                .c_str());
      } else {
        ImGui::TextUnformatted(XE_TR("Profile is not signed in"));
      }
    }
    ImGui::EndGroup();
  }
  ImGui::EndGroup();

  if (clicked) {
    ImGui::OpenPopup("Profile Menu");
  }

  if (context_menu) {
    return context_menu();
  }

  return true;
}

X_RESULT xeXamShowSigninUI(uint32_t user_index, uint32_t users_needed,
                           uint32_t flags,
                           std::function<void()> on_close = nullptr) {
  // Games seem to sit and loop until we trigger sign in notification.
  // xam 17559 (0x816C1868) does not validate the count: it only picks the
  // screen for one, two or four users. Map other counts to the nearest.
  if (users_needed != 1 && users_needed != 2 && users_needed != 4) {
    users_needed = users_needed < 2 ? 1 : (users_needed < 4 ? 2 : 4);
  }

  if (kernel_state()->xam_state()->IsUIActive()) {
    return X_ERROR_ACCESS_DENIED;
  }

  kernel_state()->xam_state()->is_xam_dialog_present_.store(true);

  auto close = [on_close](ui::SigninUI* dialog) -> void {
    if (on_close) {
      on_close();
    }
  };

  const Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();
  return xeXamDispatchDialogAsync<ui::SigninUI>(
      new ui::SigninUI(
          imgui_drawer, kernel_state()->xam_state()->profile_manager(),
          emulator->input_system()->GetLastUsedSlot(), users_needed),
      close);
}

X_RESULT xeXamShowCreateProfileUIEx(uint32_t user_index, dword_t flag,
                                    char* unkn2_ptr) {
  Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();

  if (kernel_state()->xam_state()->IsUIActive()) {
    return X_ERROR_ACCESS_DENIED;
  }

  kernel_state()->xam_state()->is_xam_dialog_present_.store(true);

  auto close = [](ui::CreateProfileUI* dialog) -> void {};

  return xeXamDispatchDialogAsync<ui::CreateProfileUI>(
      new ui::CreateProfileUI(imgui_drawer, emulator), close);
}

// The fitness body profile screen (0x816C5C50, UI 0x2103A) for a signed-in
// user; 4D53090F opens it from its profile menu.
dword_result_t XamShowFitnessBodyProfileUI_entry(dword_t unk, dword_t user_index,
                                                 dword_t unk2) {
  if (user_index >= XUserMaxUserCount) {
    return X_E_INVALIDARG;
  }
  UserProfile* user = kernel_state()->xam_state()->GetUserProfile(user_index);
  if (!user) {
    return X_E_INVALIDARG;
  }
  Emulator* emulator = kernel_state()->emulator();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();
  if (!imgui_drawer || kernel_state()->xam_state()->IsUIActive()) {
    return X_ERROR_ACCESS_DENIED;
  }
  kernel_state()->xam_state()->is_xam_dialog_present_.store(true);
  auto close = [](ui::FitnessBodyProfileUI* dialog) -> void {};
  return xeXamDispatchDialogAsync<ui::FitnessBodyProfileUI>(
      new ui::FitnessBodyProfileUI(imgui_drawer, emulator->input_system(),
                                   user->xuid(), user->name()),
      close);
}
DECLARE_XAM_EXPORT1(XamShowFitnessBodyProfileUI, kUI, kImplemented);

// Tells the player their fitness data is shared on Xbox Live (UI 0x2103C);
// nothing is shared here.
dword_result_t XamShowFitnessWarnAboutPrivacyUI_entry(dword_t unk,
                                                      dword_t user_index,
                                                      dword_t unk2) {
  if (user_index >= XUserMaxUserCount) {
    return X_E_INVALIDARG;
  }
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamShowFitnessWarnAboutPrivacyUI, kUI, kSketchy);

// Warns the player about the time a workout takes (UI 0x2103B,
// 0x816C5CC8); shown the same way as the privacy warning, so it only
// checks the user here.
dword_result_t XamShowFitnessWarnAboutTimeUI_entry(dword_t unk,
                                                   dword_t user_index,
                                                   dword_t unk2) {
  if (user_index >= XUserMaxUserCount) {
    return X_E_INVALIDARG;
  }
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamShowFitnessWarnAboutTimeUI, kUI, kSketchy);

// The Guide's "clear fitness data" screen (UI 0x21040, 0x816C5BD8), which
// asks and then calls XamFitnessClearAll. No screen here, so nothing is
// cleared: the player keeps the data unless the title clears it.
dword_result_t XamShowFitnessClearUI_entry(dword_t unk, dword_t user_index,
                                           dword_t unk2) {
  if (user_index >= XUserMaxUserCount) {
    return X_E_INVALIDARG;
  }
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamShowFitnessClearUI, kUI, kStub);

dword_result_t XamShowSigninUI_entry(dword_t users_needed, dword_t flags) {
  // xam 17559 (0x816C3CD8 -> 0x816C1868): with 0x00400000 and someone
  // already signed in, no screen opens and the call succeeds.
  if (flags & 0x00400000) {
    for (uint32_t i = 0; i < XUserMaxUserCount; ++i) {
      if (kernel_state()->xam_state()->IsUserSignedIn(i)) {
        return X_ERROR_SUCCESS;
      }
    }
  }
  return xeXamShowSigninUI(XUserIndexAny, users_needed, flags);
}
DECLARE_XAM_EXPORT1(XamShowSigninUI, kUserProfiles, kImplemented);

dword_result_t XamShowSigninUIEx_entry(
    dword_t users_needed, dword_t flags,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  // xam 17559 (0x816C1A18) hands the caller's overlapped to the guide's sign-in
  // request and returns 997: it completes when the screen closes, not when it
  // opens.
  if (!overlapped_ptr) {
    return xeXamShowSigninUI(XUserIndexAny, users_needed, flags);
  }
  const uint32_t overlapped = overlapped_ptr.guest_address();
  X_RESULT result =
      xeXamShowSigninUI(XUserIndexAny, users_needed, flags, [overlapped]() {
        kernel_state()->CompleteOverlappedImmediate(overlapped,
                                                    X_ERROR_SUCCESS);
      });
  if (result != X_ERROR_SUCCESS) {
    kernel_state()->CompleteOverlappedImmediate(overlapped, result);
  }
  return X_ERROR_IO_PENDING;
}
DECLARE_XAM_EXPORT1(XamShowSigninUIEx, kUserProfiles, kSketchy);

// The Kinect sign-in screen ("wave to sign in"): with a profile already
// signed in, the screen only opens and closes, as the console does for the
// player it engaged; otherwise the sign-in dialog picks one.
dword_result_t XamShowNuiSigninUI_entry(dword_t tracking_id, dword_t user_index,
                                        dword_t flags) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  if (cvars::kinect_auto_signin) {
    auto xam_state = kernel_state()->xam_state();
    uint32_t slot = user_index;
    if (slot >= XUserMaxUserCount) {
      slot = XUserMaxUserCount;
      for (uint32_t i = 0; i < XUserMaxUserCount; ++i) {
        if (xam_state->IsUserSignedIn(i)) {
          slot = i;
          break;
        }
      }
    }
    if (slot < XUserMaxUserCount && xam_state->IsUserSignedIn(slot)) {
      if (xam_state->IsUIActive()) {
        return X_ERROR_ACCESS_DENIED;
      }
      XELOGI("NUI: Kinect sign-in for player {:08X} kept profile slot {}",
             uint32_t(tracking_id), slot);
      // As the console does, the player's face is enrolled for the profile
      // if Kinect ID doesn't know it yet.
      // Titles may sign in without naming the player (4D530A1A from a
      // menu): then it's the engaged one, the first tracked one, or the one
      // the title last asked Kinect ID about.
      NUIController* nui = kernel_state()->nui();
      uint32_t player = tracking_id;
      if (!player) {
        player = nui->GetEngagedTrackingId();
      }
      if (!player) {
        player = xeXamNuiHudFirstTrackedId();
      }
      if (!player) {
        player = nui->GetLastAnsweredPlayer();
      }
      if (player != uint32_t(tracking_id)) {
        XELOGI("NUI: the Kinect sign-in is for player {:08X}", player);
      }
      xeXamNuiRequestEnrollment(player, slot);
      kernel_state()->BroadcastNotification(kXNotificationSystemUI, true);
      // The screen stays up while the title enrolls the player's face: when
      // it closes, the title looks for the player being the profile, and
      // calls the sign-in a failure if the enrollment isn't done.
      std::thread([]() {
        constexpr auto kEnrollmentTimeout = std::chrono::seconds(10);
        const auto deadline =
            std::chrono::steady_clock::now() + kEnrollmentTimeout;
        xe::threading::Sleep(kUIDelayMillis);
        while (kernel_state()->nui()->HasPendingEnrollment() &&
               std::chrono::steady_clock::now() < deadline) {
          xe::threading::Sleep(std::chrono::milliseconds(50));
        }
        if (kernel_state()->nui()->HasPendingEnrollment()) {
          XELOGW("NUI: the title didn't finish the Kinect ID enrollment");
        }
        kernel_state()->BroadcastNotification(kXNotificationSystemUI, false);
      }).detach();
      return X_ERROR_SUCCESS;
    }
  }
  uint32_t users_needed = 1;
  uint32_t sent_flags = flags | static_cast<uint32_t>(SigninUiFlags::NUI);
  // xeXamNuiHudCheck(tracking_id) = success then continue else return
  return xeXamShowSigninUI(user_index, users_needed, sent_flags);
}
DECLARE_XAM_EXPORT1(XamShowNuiSigninUI, kUserProfiles, kSketchy);

dword_result_t XamShowSigninUIp_entry(dword_t user_index, dword_t users_needed,
                                      dword_t flags) {
  return xeXamShowSigninUI(user_index, users_needed, flags);
}
DECLARE_XAM_EXPORT1(XamShowSigninUIp, kUserProfiles, kImplemented);

dword_result_t XamShowCreateProfileUIEx_entry(dword_t user_index, dword_t flag,
                                              lpstring_t unkn2_ptr) {
  return xeXamShowCreateProfileUIEx(user_index, flag, unkn2_ptr);
}
DECLARE_XAM_EXPORT1(XamShowCreateProfileUIEx, kUserProfiles, kImplemented);

dword_result_t XamShowCreateProfileUI_entry(dword_t user_index, dword_t flag) {
  return xeXamShowCreateProfileUIEx(user_index, flag, 0);
}
DECLARE_XAM_EXPORT1(XamShowCreateProfileUI, kUserProfiles, kImplemented);

dword_result_t XamShowAchievementsUI_entry(dword_t user_index,
                                           dword_t title_id) {
  auto user = kernel_state()->xam_state()->GetUserProfile(user_index);
  if (!user) {
    return X_ERROR_NO_SUCH_USER;
  }

  uint32_t proper_title_id =
      title_id ? title_id.value()
               : kernel_state()->xam_state()->spa_info()->title_id();

  const auto info =
      kernel_state()->xam_state()->user_tracker()->GetUserTitleInfo(
          user->xuid(), proper_title_id);

  if (!info) {
    return X_ERROR_NO_SUCH_USER;
  }

  xe::ui::ImGuiDrawer* imgui_drawer =
      kernel_state()->emulator()->imgui_drawer();
  xe::hid::InputSystem* input_system =
      kernel_state()->emulator()->input_system();

  auto close = [](ui::GameAchievementsUI* dialog) -> void {};
  return xeXamDispatchDialogAsync<ui::GameAchievementsUI>(
      new ui::GameAchievementsUI(imgui_drawer, input_system, &info.value(),
                                 user),
      close);
}
DECLARE_XAM_EXPORT1(XamShowAchievementsUI, kUserProfiles, kImplemented);

dword_result_t XamShowGamerCardUI_entry(dword_t user_index) {
  auto user = kernel_state()->xam_state()->GetUserProfile(user_index);
  if (!user) {
    return X_ERROR_ACCESS_DENIED;
  }

  xe::ui::ImGuiDrawer* imgui_drawer =
      kernel_state()->emulator()->imgui_drawer();

  auto close = [](ui::GamercardUI* dialog) -> void {};
  return xeXamDispatchDialogAsync<ui::GamercardUI>(
      new ui::GamercardUI(kernel_state()->emulator()->display_window(),
                          imgui_drawer, kernel_state(), user->xuid()),
      close);
}
DECLARE_XAM_EXPORT1(XamShowGamerCardUI, kUserProfiles, kImplemented);

dword_result_t XamShowEditProfileUI_entry(dword_t user_index) {
  auto user = kernel_state()->xam_state()->GetUserProfile(user_index);
  if (!user) {
    return X_ERROR_ACCESS_DENIED;
  }

  xe::ui::ImGuiDrawer* imgui_drawer =
      kernel_state()->emulator()->imgui_drawer();

  auto close = [](ui::GamercardUI* dialog) -> void {};
  return xeXamDispatchDialogAsync<ui::GamercardUI>(
      new ui::GamercardUI(kernel_state()->emulator()->display_window(),
                          imgui_drawer, kernel_state(), user->xuid()),
      close);
}
DECLARE_XAM_EXPORT1(XamShowEditProfileUI, kUserProfiles, kImplemented);

bool xeXamChooseIndieGame(std::string* file_name, uint32_t* device_id,
                          std::string* display_name) {
  const Emulator* emulator = kernel_state()->emulator();
  if (!emulator->display_window() || !emulator->imgui_drawer()) {
    return false;
  }

  auto games = kernel_state()->content_manager()->ListContent(
      static_cast<uint32_t>(DummyDeviceId::HDD), 0, kXN_2002,
      XContentType::kMarketplaceContent);
  std::sort(
      games.begin(), games.end(),
      [](const XCONTENT_AGGREGATE_DATA& a, const XCONTENT_AGGREGATE_DATA& b) {
        return a.display_name() < b.display_name();
      });
  std::vector<ui::DiscSwapUI::DiscInfo> items;
  for (const auto& game : games) {
    const std::string name = xe::to_utf8(game.display_name());
    items.push_back({name.empty() ? game.file_name() : name,
                     xe::to_path(game.file_name())});
  }

  const bool none_installed = items.empty();
  // DiscSwapUI shows what follows "ERROR: " as the error.
  const std::string message =
      none_installed
          ? std::string("ERROR: ") +
                XE_TR("No indie games are installed. Install one with "
                      "Tools > Install Content, then try again.")
          : std::string();
  std::filesystem::path chosen;
  auto close = [&chosen](ui::DiscSwapUI* dialog) -> X_RESULT {
    if (dialog->result() == ui::DiscSwapResult::kSelected) {
      chosen = dialog->selected_path();
    }
    return X_ERROR_SUCCESS;
  };
  kernel_state()->xam_state()->is_xam_dialog_present_.store(true);
  xeXamDispatchDialog<ui::DiscSwapUI>(
      new ui::DiscSwapUI(emulator->imgui_drawer(), emulator->input_system(),
                         message, items, none_installed, XE_TR("Indie Games"),
                         XE_TR("Select a game to play:"),
                         /*allow_browse=*/false),
      close, /*overlapped=*/0);

  for (size_t i = 0; i < games.size(); ++i) {
    if (!chosen.empty() && items[i].path == chosen) {
      *file_name = games[i].file_name();
      *device_id = games[i].device_id;
      *display_name = items[i].label;
      return true;
    }
  }
  return false;
}

// UI
dword_result_t XamShowNuiTroubleshooterUI_entry(dword_t user_index,
                                                dword_t tracking_id,
                                                dword_t flags) {
  /* Notes:
     - calls XamPackageManagerGetExperienceMode(&var) with var = 1
     - If returns less than zero or (var & 1) == 0 then get error message:
       - if XamPackageManagerGetExperienceMode = 0 then call XamShowMessageBoxUI
         - if XamShowMessageBoxUI returns 0x3e5 then XamShowNuiTroubleshooterUI
     returns 0
       - else XamShowNuiTroubleshooterUI returns 0x65b and call another func
     - else:
       - call XamNuiHudSetEngagedTrackingID(tracking_id) and doesn't care aboot
     return and set var2 = 2
       - checks if (flag & 0x800000) == 0
         - if true call XamNuiGetDeviceStatus.
           - if XamNuiGetDeviceStatus != 0 set var2 = 3
       - else var2 = 4
       - XamAppRequestLoadEx(var2);
       - if return = 0 then XamShowNuiTroubleshooterUI returns 5
       - else set buffer[8] and call
     XMsgSystemProcessCall(0xfe,0x21028,buffer,0xc);
     - XamNuiNatalCameraUpdateComplete calls
     XamShowNuiTroubleshooterUI(0xff,0,0) if param = -0x7ff8fffe
  */

  // With a sensor, the player is engaged and the Kinect Tuner opens
  // (0x21028), without holding the title, which waits for it on its own
  // thread. Without one, xam tells the player the sensor isn't there.
  const Emulator* emulator = kernel_state()->emulator();
  xe::ui::Window* display_window = emulator->display_window();
  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();
  if (!display_window || !imgui_drawer) {
    return X_ERROR_SUCCESS;
  }
  NUIController* nui = kernel_state()->nui();
  if (nui->IsDeviceReady()) {
    if (tracking_id) {
      nui->SetEngagedTrackingId(tracking_id);
    }
    xe::hid::InputSystem* input_system = emulator->input_system();
    display_window->app_context().CallInUIThread(
        [imgui_drawer, input_system]() {
          new ui::KinectTunerUI(imgui_drawer, input_system);
        });
    return X_ERROR_SUCCESS;
  }
  xe::threading::Fence fence;
  if (display_window->app_context().CallInUIThreadSynchronous([&]() {
        xe::ui::ImGuiDialog::ShowMessageBox(
            imgui_drawer, "Kinect",
            XE_TR("The Kinect sensor isn't connected. Connect it and set "
                  "allow_kinect_camera, or play a recording with "
                  "kinect_replay_path."))
            ->Then(&fence);
      })) {
    kernel_state()->xam_state()->is_xam_dialog_present_.store(true);
    GuestScheduler::WaitOnFence(fence);
    kernel_state()->xam_state()->is_xam_dialog_present_.store(false);
  }
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamShowNuiTroubleshooterUI, kNone, kImplemented);

dword_result_t XamShowNuiHardwareRequiredUI_entry(unknown_t unk1) {
  if (unk1 != 0) {
    return X_ERROR_INVALID_PARAMETER;
  }

  return XamShowNuiTroubleshooterUI_entry(0xff, 0, 0x400000);
}
DECLARE_XAM_EXPORT1(XamShowNuiHardwareRequiredUI, kNone, kImplemented);

// The Guide, as the guide button menu. xam shows it and returns without
// waiting, with XN_SYS_UI while it's open.
static std::atomic<bool> guide_open = false;

bool xeXamIsGuideOpen() { return guide_open; }

X_RESULT xeXamShowGuide() {
  auto show_guide = kernel_state()->emulator()->on_show_guide();
  if (!show_guide || guide_open.exchange(true)) {
    // As xam when it can't load the Guide.
    return X_ERROR_ACCESS_DENIED;
  }
  kernel_state()->BroadcastNotification(kXNotificationSystemUI, true);
  if (!show_guide([]() {
        guide_open = false;
        // The menu can outlive the kernel, closed after the emulator stopped.
        if (KernelState* state = kernel_state()) {
          state->BroadcastNotification(kXNotificationSystemUI, false);
        }
      })) {
    guide_open = false;
    kernel_state()->BroadcastNotification(kXNotificationSystemUI, false);
    return X_ERROR_ACCESS_DENIED;
  }
  return X_ERROR_SUCCESS;
}

dword_result_t XamShowGuideUI_entry(dword_t user_index) {
  return xeXamShowGuide();
}
DECLARE_XAM_EXPORT1(XamShowGuideUI, kUI, kImplemented);

// The Kinect Guide (0x816C3590): xam checks the HUD, engaging the player,
// then shows the Guide (message 0x21030). 4D5308C9 opens it from its pause
// menu.
dword_result_t XamShowNuiGuideUI_entry(dword_t tracking_id, dword_t unk2) {
  X_RESULT result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (!result) {
    result = xeXamShowGuide();
  }
  return result;
}
DECLARE_XAM_EXPORT1(XamShowNuiGuideUI, kUI, kImplemented);

// The other Kinect versions of xam's screens check the NUI HUD, engaging the
// player, and then show the screen (0x816C4718, 0x816C4D88, 0x816C4188 and
// 0x816C21C8).
dword_result_t XamShowNuiAchievementsUI_entry(dword_t tracking_id,
                                              dword_t user_index,
                                              dword_t title_id) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  return XamShowAchievementsUI_entry(user_index, title_id);
}
DECLARE_XAM_EXPORT1(XamShowNuiAchievementsUI, kUI, kImplemented);

dword_result_t XamShowNuiMarketplaceUI_entry(
    dword_t tracking_id, dword_t user_index, dword_t ui_type,
    qword_t offer_id, dword_t offer_type, dword_t content_category,
    dword_t title_id) {
  if (user_index >= XUserMaxUserCount ||
      (ui_type != 0 && ui_type != 1 && ui_type != 4 && ui_type != 5)) {
    return X_ERROR_INVALID_PARAMETER;
  }
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  return XamShowMarketplaceUI_entry(user_index, ui_type, offer_id, offer_type,
                                    content_category, title_id);
}
DECLARE_XAM_EXPORT1(XamShowNuiMarketplaceUI, kUI, kSketchy);

dword_result_t XamShowNuiMarketplaceDownloadItemsUI_entry() {
  // Not in xam's Kinect screens.
  return 0x78;  // ERROR_CALL_NOT_IMPLEMENTED
}
DECLARE_XAM_EXPORT1(XamShowNuiMarketplaceDownloadItemsUI, kUI, kImplemented);

// xam shows another player's gamer card from Xbox Live, and refuses one of
// the user's own XUIDs. Here only the signed-in profiles have gamer cards.
dword_result_t XamShowNuiGamerCardUIForXUID_entry(dword_t tracking_id,
                                                  dword_t user_index,
                                                  qword_t xuid) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  for (uint32_t i = 0; i < XUserMaxUserCount; ++i) {
    auto user = kernel_state()->xam_state()->GetUserProfile(i);
    if (xuid && user && user->xuid() == xuid) {
      return XamShowGamerCardUI_entry(i);
    }
  }
  return X_ERROR_ACCESS_DENIED;
}
DECLARE_XAM_EXPORT1(XamShowNuiGamerCardUIForXUID, kUI, kSketchy);

dword_result_t XamShowNuiControllerRequiredUI_entry(dword_t tracking_id) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  const Emulator* emulator = kernel_state()->emulator();
  kernel_state()->xam_state()->is_xam_dialog_present_.store(true);
  return xeXamDispatchDialogAsync<MessageBoxDialog>(
      new MessageBoxDialog(emulator->imgui_drawer(), emulator->input_system(),
                           XE_TR("Controller required"),
                           XE_TR("Connect a controller to continue."),
                           {XE_TR("OK")}, 0),
      [](MessageBoxDialog*) {});
}
DECLARE_XAM_EXPORT1(XamShowNuiControllerRequiredUI, kUI, kImplemented);

// The Kinect versions of the Xbox Live screens (friends 0x21033, friend
// request 0x21036, game invite 0x21035, party 0x21034, messages 0x21038,
// video rich presence 0x21025) check the NUI HUD and then need the profile on
// Xbox Live, which no profile is here: xam answers 0x4DD (not logged on) for
// a signed-in profile, 0x525 (no such user) otherwise, or 5 (access denied).
static X_RESULT CheckNuiLiveScreen(uint32_t tracking_id, uint32_t user_index,
                                   bool access_denied) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  if (access_denied) {
    return X_ERROR_ACCESS_DENIED;
  }
  return user_index < XUserMaxUserCount &&
                 kernel_state()->xam_state()->IsUserSignedIn(user_index)
             ? X_ERROR_NOT_LOGGED_ON
             : X_ERROR_NO_SUCH_USER;
}

dword_result_t XamShowNuiFriendsUI_entry(dword_t tracking_id,
                                         dword_t user_index) {
  return CheckNuiLiveScreen(tracking_id, user_index, false);
}
DECLARE_XAM_EXPORT1(XamShowNuiFriendsUI, kUI, kImplemented);

dword_result_t XamShowNuiFriendRequestUI_entry(dword_t tracking_id,
                                               dword_t user_index,
                                               qword_t xuid) {
  return CheckNuiLiveScreen(tracking_id, user_index, false);
}
DECLARE_XAM_EXPORT1(XamShowNuiFriendRequestUI, kUI, kImplemented);

dword_result_t XamShowNuiGameInviteUI_entry(dword_t tracking_id,
                                            dword_t user_index,
                                            lpqword_t xuids, dword_t xuid_count,
                                            lpvoid_t text) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  if (!xuid_count) {
    return X_ERROR_INVALID_PARAMETER;
  }
  return CheckNuiLiveScreen(tracking_id, user_index, false);
}
DECLARE_XAM_EXPORT1(XamShowNuiGameInviteUI, kUI, kImplemented);

dword_result_t XamShowNuiCommunitySessionsUI_entry(dword_t tracking_id,
                                                   dword_t user_index) {
  return CheckNuiLiveScreen(tracking_id, user_index, false);
}
DECLARE_XAM_EXPORT1(XamShowNuiCommunitySessionsUI, kUI, kImplemented);

dword_result_t XamShowNuiPartyUI_entry(dword_t tracking_id,
                                       dword_t user_index) {
  return CheckNuiLiveScreen(tracking_id, user_index, true);
}
DECLARE_XAM_EXPORT1(XamShowNuiPartyUI, kUI, kImplemented);

dword_result_t XamShowNuiMessagesUI_entry(dword_t tracking_id,
                                          dword_t user_index) {
  return CheckNuiLiveScreen(tracking_id, user_index, true);
}
DECLARE_XAM_EXPORT1(XamShowNuiMessagesUI, kUI, kImplemented);

dword_result_t XamShowNuiVideoRichPresenceUI_entry(
    dword_t user_index, dword_t tracking_id, dword_t unk1, dword_t unk2,
    dword_t unk3, pointer_t<XAM_OVERLAPPED> overlapped) {
  return CheckNuiLiveScreen(tracking_id, user_index, true);
}
DECLARE_XAM_EXPORT1(XamShowNuiVideoRichPresenceUI, kUI, kSketchy);

// Only checks the HUD in this xam.
static X_RESULT CheckLiveScreen(uint32_t user_index);

// After the HUD check xam 17559 (0x816C2350) goes through the Live screens'
// launcher (0x816C1718, message 0x21032): 5 off Live, 0 on it.
dword_result_t XamShowNuiJoinSessionInProgressUI_entry(dword_t tracking_id,
                                                       dword_t user_index,
                                                       qword_t xuid) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowNuiJoinSessionInProgressUI, kUI, kImplemented);

// The Xbox Live screens without the Kinect check (friends, players, messages,
// friend request, game invite, message compose, player review). In xam 17559
// they fill a request and pass it to one function (0x816C1718) that starts
// from 5 (access denied) and goes on only when the user is signed in to Xbox
// Live (XamUserGetSigninState == 2; for 0xFF, any user on Live). Then it sends
// the request to the guide app (0xFE) and returns its answer, 0 when it is
// done; it never returns 0x4DD. There is no guide screen for them here, so a
// user on Live gets 0 as if the screen had closed.
static X_RESULT CheckLiveScreen(uint32_t user_index) {
  auto* xam_state = kernel_state()->xam_state();
  auto on_live = [xam_state](uint32_t index) {
    if (!xam_state->IsUserSignedIn(index)) {
      return false;
    }
    const auto& profile = xam_state->GetUserProfile(index);
    return profile && profile->signin_state() ==
                          static_cast<uint32_t>(SignInState::SignedInToLive);
  };
  if (user_index == XUserIndexAny) {
    for (uint32_t i = 0; i < XUserMaxUserCount; ++i) {
      if (on_live(i)) {
        return X_ERROR_SUCCESS;
      }
    }
    return X_ERROR_ACCESS_DENIED;
  }
  if (user_index < XUserMaxUserCount && on_live(user_index)) {
    return X_ERROR_SUCCESS;
  }
  return X_ERROR_ACCESS_DENIED;
}

dword_result_t XamShowFriendsUI_entry(dword_t user_index) {
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowFriendsUI, kUI, kSketchy);

dword_result_t XamShowPlayersUI_entry(dword_t user_index) {
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowPlayersUI, kUI, kSketchy);

dword_result_t XamShowMessagesUI_entry(dword_t user_index) {
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowMessagesUI, kUI, kSketchy);

dword_result_t XamShowFriendRequestUI_entry(dword_t user_index, qword_t xuid) {
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowFriendRequestUI, kUI, kSketchy);

dword_result_t XamShowPlayerReviewUI_entry(dword_t user_index, qword_t xuid) {
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowPlayerReviewUI, kUI, kSketchy);

dword_result_t XamShowGameInviteUI_entry(dword_t user_index, lpqword_t xuids,
                                         dword_t xuid_count, lpvoid_t text) {
  if (!xuid_count) {
    return X_ERROR_INVALID_PARAMETER;
  }
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowGameInviteUI, kUI, kSketchy);

dword_result_t XamShowMessageComposeUI_entry(dword_t user_index,
                                             lpqword_t xuids,
                                             dword_t xuid_count,
                                             lpvoid_t text) {
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowMessageComposeUI, kUI, kSketchy);

// XamShowCustomMessageComposeUI (0x816C2D88 in xam 17559) checks its arguments
// first and answers ERROR_INVALID_PARAMETER (0x57) for a user index of 4 or
// more, flags other than the two low bits, or either of its two texts being
// null; only the checks that are certain are made here, as the others (limits
// on a string and a list further along its arguments) were not worked out.
// Past them it is the same request as the screens above.
dword_result_t XamShowCustomMessageComposeUI_entry(
    dword_t user_index, lpqword_t xuids, dword_t xuid_count, dword_t flags,
    lpvoid_t title, lpvoid_t text, lpvoid_t initial_text) {
  if (user_index >= XUserMaxUserCount || (flags & ~3u) || !title || !text) {
    return X_ERROR_INVALID_PARAMETER;
  }
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowCustomMessageComposeUI, kUI, kSketchy);

// The code of these two was not read; they are taken to be the same request as
// the other Live screens.
dword_result_t XamShowQuickChatUI_entry(dword_t user_index) {
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowQuickChatUI, kUI, kSketchy);

dword_result_t XamShowCustomPlayerListUI_entry(dword_t user_index) {
  return CheckLiveScreen(user_index);
}
DECLARE_XAM_EXPORT1(XamShowCustomPlayerListUI, kUI, kSketchy);

// Like the Kinect version: a gamer card from Live is not available, so only
// the signed-in profiles' own cards are shown.
dword_result_t XamShowGamerCardUIForXUID_entry(dword_t user_index,
                                               qword_t xuid) {
  for (uint32_t i = 0; i < XUserMaxUserCount; ++i) {
    auto user = kernel_state()->xam_state()->GetUserProfile(i);
    if (xuid && user && user->xuid() == xuid) {
      return XamShowGamerCardUI_entry(i);
    }
  }
  return X_ERROR_ACCESS_DENIED;
}
DECLARE_XAM_EXPORT1(XamShowGamerCardUIForXUID, kUI, kSketchy);

// The games screen, which xam opens with the achievements message (0x21008).
dword_result_t XamShowNuiGamesUI_entry(dword_t tracking_id, dword_t user_index,
                                       dword_t title_id) {
  auto result = kernel_state()->nui()->NuiHudCheck(tracking_id);
  if (result) {
    return result;
  }
  return XamShowAchievementsUI_entry(user_index, 0);
}
DECLARE_XAM_EXPORT1(XamShowNuiGamesUI, kUI, kSketchy);

}  // namespace xam
}  // namespace kernel
}  // namespace xe

DECLARE_XAM_EMPTY_REGISTER_EXPORTS(UI);
