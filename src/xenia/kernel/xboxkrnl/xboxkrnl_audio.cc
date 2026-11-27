/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <atomic>
#include <bit>

#include "xenia/base/clock.h"
#include "xenia/apu/audio_system.h"
#include "xenia/emulator.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/kinect/kinect_audio.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/util/xaudio_change_mask.h"
#include "xenia/kernel/util/xaudio_driver_perf.h"
#include "xenia/kernel/util/xaudio_speaker_override.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_private.h"
#include "xenia/xbox.h"

namespace xe {
namespace kernel {
namespace xboxkrnl {

static xe::kernel::util::VoiceCategoryChangeMask g_voice_change_mask;

// Read in the 1888 kernel: the speaker configuration is one variable of the
// audio driver. XAudioGetSpeakerConfig (0x800C87A8) stores it through the
// pointer and returns 0; XAudioSetSpeakerConfig (0x800C8940) replaces it and
// returns 0 (when bit 16, 0x10000, changes it also tells the driver, which
// isn't done here). Until a title sets it, it is the console setting.
static std::atomic<bool> g_speaker_config_set{false};
static std::atomic<uint32_t> g_speaker_config{0};

dword_result_t XAudioGetSpeakerConfig_entry(lpdword_t config_ptr) {
  if (g_speaker_config_set) {
    *config_ptr = g_speaker_config.load();
    return X_ERROR_SUCCESS;
  }
  kernel_state()->xconfig()->ReadSetting(
      XCONFIG_USER_CATEGORY,
      XCONFIG_USER_CATEGORY_ENTRIES::XCONFIG_USER_AUDIO_FLAGS, config_ptr);
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(XAudioGetSpeakerConfig, kAudio, kImplemented);

// Kernel 17559 (0x8012D5D8 -> 0x8012D0E0, rlwinm em 0x8012D0F8): guarda a
// configuração sem o bit 0x40000000. Os efeitos dos bits 31/30 e 0x10000 no
// driver de áudio não existem aqui.
dword_result_t XAudioSetSpeakerConfig_entry(dword_t config) {
  g_speaker_config = util::SpeakerConfigStored(config.value());
  g_speaker_config_set = true;
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(XAudioSetSpeakerConfig, kAudio, kSketchy);

// Kernel 17559 (0x8012D5F0): ver util/xaudio_speaker_override.h. A atual é a
// mesma variável que o Get lê (aqui, a da configuração do console até um Set).
dword_result_t XAudioOverrideSpeakerConfig_entry(dword_t config) {
  uint32_t current = g_speaker_config.load();
  if (!g_speaker_config_set) {
    xe::be<uint32_t> console_config = 0;
    kernel_state()->xconfig()->ReadSetting(
        XCONFIG_USER_CATEGORY,
        XCONFIG_USER_CATEGORY_ENTRIES::XCONFIG_USER_AUDIO_FLAGS,
        &console_config);
    current = console_config;
  }
  uint32_t stored = 0;
  const uint32_t status =
      util::SpeakerConfigOverride(current, config.value(), &stored);
  if (status == 0) {
    g_speaker_config = stored;
    g_speaker_config_set = true;
  }
  return status;
}
DECLARE_XBOXKRNL_EXPORT1(XAudioOverrideSpeakerConfig, kAudio, kSketchy);

// Kernel 17559 (0x8012FCF8 -> 0x8012FA90): zera 48 bytes, preenche contadores
// do driver conforme o tipo (aqui não existem: ficam 0) e grava em +32 a
// frequência do contador (ver util/xaudio_driver_perf.h). A forma antiga tratava o
// primeiro argumento como um handle 0x4155xxxx, o que o kernel não faz.
dword_result_t XAudioQueryDriverPerformance_entry(lpvoid_t out_ptr,
                                                  dword_t type) {
  if (!out_ptr) {
    return X_E_INVALIDARG;
  }
  xe::kernel::util::FillXAudioDriverPerformance(out_ptr,
                                                Clock::guest_tick_frequency());
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(XAudioQueryDriverPerformance, kAudio, kSketchy);

// Kernel 1888 (0x800C8FE0 -> 0x800C8D00): o handle deve ser um dos 8 clientes
// do driver (aqui 0x4155 no alto e o índice nos 16 bits baixos, como o resto
// do emulador), senão 0x80070057. Devolve a máscara do cliente e a zera.
dword_result_t XAudioGetVoiceCategoryVolumeChangeMask_entry(
    lpunknown_t driver_ptr, lpdword_t out_ptr) {
  xe::threading::MaybeYield();

  uint32_t handle = driver_ptr.guest_address();
  uint32_t mask = 0;
  if ((handle >> 16) != 0x4155 ||
      !g_voice_change_mask.Take(handle & 0xFFFF, &mask) || !out_ptr) {
    return xe::kernel::util::VoiceCategoryChangeMask::kInvalid;
  }
  *out_ptr = mask;
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT2(XAudioGetVoiceCategoryVolumeChangeMask, kAudio,
                         kImplemented, kHighFrequency);

// Lidas no kernel 1888: XAudioGetVoiceCategoryVolume (0x800C8620) e
// XAudioSetVoiceCategoryVolume (0x800C8FF8) guardam um float por categoria
// (0..31); com a categoria >= 32 devolvem 0x80070057 sem tocar em nada, e o
// Get devolve o último valor que o Set gravou (o valor em f1). O valor
// inicial fica em memória fora da imagem, então 1.0f (sem atenuação) é
// SUPOSTO. O Set também marca a máscara de mudança dos 8 clientes.
static std::atomic<float> xaudio_voice_category_volume[32] = {
    1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
    1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
    1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};

dword_result_t XAudioGetVoiceCategoryVolume_entry(dword_t category,
                                                  lpfloat_t out_ptr) {
  if (category >= 32) {
    return 0x80070057;
  }
  *out_ptr = xaudio_voice_category_volume[category].load();
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT2(XAudioGetVoiceCategoryVolume, kAudio, kImplemented,
                         kHighFrequency);

dword_result_t XAudioSetVoiceCategoryVolume_entry(
    dword_t category, const ppc_context_t& ctx) {
  if (category >= 32) {
    return 0x80070057;
  }
  xaudio_voice_category_volume[category].store(
      static_cast<float>(ctx->f[1]));
  g_voice_change_mask.Mark(category);
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(XAudioSetVoiceCategoryVolume, kAudio, kImplemented);

// The ducker lowers the title's volume while the system plays its own sound (a
// party chat, a guide sound). No ducking is applied here: what is kept is what
// was set, so a title or the xam reads back what it wrote.
//
// From the callers in xam 17559 (0x81a44390, 0x81a4473c, 0x81a44788,
// 0x81a44794, 0x81a4439c, 0x81a44824, 0x819020a0): the getters take no argument
// and give a float in f1, which is compared or scaled right after the call;
// XAudioSetDuckerLevel takes one float in f1 (a linear gain, 10^((n-10)*0.15),
// 1.0 at the loudest setting); XAudioEnableDucker takes a BOOL in r3 and its
// result is dropped. The other setters are read as floats by symmetry, which
// no caller proves, and IsDuckerEnabled's contract was not seen at all (it
// gives the flag in r3). The getters used to take a pointer in r3 and write
// 0 through it: r3 was whatever the caller had left there.
static std::atomic<uint32_t> xaudio_ducker_enabled{0};

struct XAudioDuckerFloat {
  std::atomic<uint32_t> bits;
  explicit XAudioDuckerFloat(float value) : bits(std::bit_cast<uint32_t>(value)) {}
  float get() const { return std::bit_cast<float>(bits.load()); }
  void set(float value) { bits = std::bit_cast<uint32_t>(value); }
};

// The values kernel 17559 writes at boot (0x8012E834..0x8012E888).
static XAudioDuckerFloat xaudio_ducker_level{0.25f};
static XAudioDuckerFloat xaudio_ducker_threshold{0.0031623f};
static XAudioDuckerFloat xaudio_ducker_attack{0.05f};
static XAudioDuckerFloat xaudio_ducker_release{0.25f};
static XAudioDuckerFloat xaudio_ducker_hold{0.5f};

dword_result_t XAudioEnableDucker_entry(dword_t enable) {
  xaudio_ducker_enabled = enable ? 1 : 0;
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(XAudioEnableDucker, kAudio, kSketchy);

dword_result_t XAudioIsDuckerEnabled_entry() {
  return xaudio_ducker_enabled.load();
}
DECLARE_XBOXKRNL_EXPORT1(XAudioIsDuckerEnabled, kAudio, kSketchy);

#define XAUDIO_DUCKER_GETTER(Name, Var)                       \
  dword_result_t Name##_entry(const ppc_context_t& ctx) {     \
    ctx->f[1] = Var.get();                                    \
    return X_ERROR_SUCCESS;                                   \
  }                                                           \
  DECLARE_XBOXKRNL_EXPORT1(Name, kAudio, kSketchy);

#define XAUDIO_DUCKER_SETTER(Name, Var)                       \
  dword_result_t Name##_entry(const ppc_context_t& ctx) {     \
    Var.set(static_cast<float>(ctx->f[1]));                   \
    return X_ERROR_SUCCESS;                                   \
  }                                                           \
  DECLARE_XBOXKRNL_EXPORT1(Name, kAudio, kSketchy);

XAUDIO_DUCKER_GETTER(XAudioGetDuckerLevel, xaudio_ducker_level)
XAUDIO_DUCKER_GETTER(XAudioGetDuckerThreshold, xaudio_ducker_threshold)
XAUDIO_DUCKER_GETTER(XAudioGetDuckerAttackTime, xaudio_ducker_attack)
XAUDIO_DUCKER_GETTER(XAudioGetDuckerReleaseTime, xaudio_ducker_release)
XAUDIO_DUCKER_GETTER(XAudioGetDuckerHoldTime, xaudio_ducker_hold)
XAUDIO_DUCKER_SETTER(XAudioSetDuckerLevel, xaudio_ducker_level)
XAUDIO_DUCKER_SETTER(XAudioSetDuckerThreshold, xaudio_ducker_threshold)
XAUDIO_DUCKER_SETTER(XAudioSetDuckerAttackTime, xaudio_ducker_attack)
XAUDIO_DUCKER_SETTER(XAudioSetDuckerReleaseTime, xaudio_ducker_release)
XAUDIO_DUCKER_SETTER(XAudioSetDuckerHoldTime, xaudio_ducker_hold)

dword_result_t XAudioRegisterRenderDriverClient_entry(lpdword_t callback_ptr,
                                                      lpdword_t driver_ptr) {
  if (!callback_ptr) {
    return X_E_INVALIDARG;
  }

  uint32_t callback = callback_ptr[0];

  if (!callback) {
    return X_E_INVALIDARG;
  }
  uint32_t callback_arg = callback_ptr[1];

  auto audio_system = kernel_state()->emulator()->audio_system();

  size_t index;
  auto result = audio_system->RegisterClient(callback, callback_arg, &index);
  if (XFAILED(result)) {
    return result;
  }

  assert_true(!(index & ~0x0000FFFF));
  *driver_ptr = 0x41550000 | (static_cast<uint32_t>(index) & 0x0000FFFF);
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(XAudioRegisterRenderDriverClient, kAudio,
                         kImplemented);

dword_result_t XAudioUnregisterRenderDriverClient_entry(
    lpunknown_t driver_ptr) {
  assert_true((driver_ptr.guest_address() & 0xFFFF0000) == 0x41550000);

  auto audio_system = kernel_state()->emulator()->audio_system();
  audio_system->UnregisterClient(driver_ptr.guest_address() & 0x0000FFFF);
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(XAudioUnregisterRenderDriverClient, kAudio,
                         kImplemented);

dword_result_t XAudioSubmitRenderDriverFrame_entry(lpunknown_t driver_ptr,
                                                   lpunknown_t samples_ptr) {
  assert_true((driver_ptr.guest_address() & 0xFFFF0000) == 0x41550000);

  auto audio_system = kernel_state()->emulator()->audio_system();
  auto samples =
      kernel_state()->memory()->TranslateVirtual<float*>(samples_ptr);
  audio_system->SubmitFrame(driver_ptr.guest_address() & 0x0000FFFF, samples);

  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT2(XAudioSubmitRenderDriverFrame, kAudio, kImplemented,
                         kHighFrequency);

// The echo cancellation (MEC) client of a Kinect title's NUI audio:
// {callback, argument}, called every 256-sample frame of the render driver
// (5.33 ms, a tic), when it reads the microphones and the played frame.
dword_result_t XAudioRegisterRenderDriverMECClient_entry(lpdword_t client,
                                                         lpdword_t handle) {
  if (!client || !client[0] || !handle) {
    return X_E_INVALIDARG;
  }
  uint32_t mec_handle = 0;
  const X_STATUS result = kernel_state()->nui()->audio()->RegisterMecClient(
      client[0], client[1], &mec_handle);
  if (XFAILED(result)) {
    return result;
  }
  *handle = mec_handle;
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(XAudioRegisterRenderDriverMECClient, kAudio,
                         kImplemented);

dword_result_t XAudioUnregisterRenderDriverMECClient_entry(dword_t handle) {
  kernel_state()->nui()->audio()->UnregisterMecClient(handle);
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(XAudioUnregisterRenderDriverMECClient, kAudio,
                         kImplemented);

dword_result_t XAudioGetRenderDriverTic_entry() {
  return kernel_state()->nui()->audio()->render_tic();
}
DECLARE_XBOXKRNL_EXPORT2(XAudioGetRenderDriverTic, kAudio, kImplemented,
                         kHighFrequency);

// What the console plays, which the title cancels from the microphones.
dword_result_t XAudioCaptureRenderDriverFrame_entry(dword_t handle,
                                                    lpvoid_t buffer) {
  if (buffer) {
    kernel_state()->emulator()->audio_system()->CaptureLastFrame(
        buffer.as<uint8_t*>());
  }
  return X_ERROR_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT2(XAudioCaptureRenderDriverFrame, kAudio, kImplemented,
                         kHighFrequency);

}  // namespace xboxkrnl
}  // namespace kernel
}  // namespace xe

DECLARE_XBOXKRNL_EMPTY_REGISTER_EXPORTS(Audio);
