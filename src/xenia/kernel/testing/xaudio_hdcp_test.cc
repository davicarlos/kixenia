/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/hdcp.h"
#include "xenia/kernel/util/xaudio_speaker_override.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XAudioOverrideSpeakerConfig: sem mudança devolve 1", "[xaudio]") {
  uint32_t stored = 0xDEAD;
  REQUIRE(SpeakerConfigOverride(0x80010003, 0x80010000, &stored) == 1);
  REQUIRE(stored == 0xDEAD);
  // Bits fora de 0x80010000 no argumento não contam para "mudou".
  REQUIRE(SpeakerConfigOverride(0x00000003, 0x00000004, &stored) == 1);
}

TEST_CASE("XAudioOverrideSpeakerConfig: OR com o argumento inteiro",
          "[xaudio]") {
  uint32_t stored = 0;
  REQUIRE(SpeakerConfigOverride(0x40000003, 0x00010004, &stored) == 0);
  REQUIRE(stored == 0x00010007);
  REQUIRE(SpeakerConfigOverride(0x80000000, 0, &stored) == 0);
  REQUIRE(stored == 0);
}

TEST_CASE("XAudioSetSpeakerConfig: tira o bit 0x40000000", "[xaudio]") {
  REQUIRE(SpeakerConfigStored(0x40010001) == 0x00010001);
}

TEST_CASE("VdRegisterHDCPNotification: ordem decrescente, iguais no fim",
          "[hdcp]") {
  HdcpNotificationList list;
  list.Register(0x100, 5);
  list.Register(0x200, 9);
  list.Register(0x300, 5);
  list.Register(0x400, 1);
  const auto& e = list.entries();
  REQUIRE(e.size() == 4);
  REQUIRE(e[0].address == 0x200);
  REQUIRE(e[1].address == 0x100);
  REQUIRE(e[2].address == 0x300);
  REQUIRE(e[3].address == 0x400);
  list.Unregister(0x999);
  REQUIRE(list.entries().size() == 4);
  list.Unregister(0x100);
  REQUIRE(list.entries().size() == 3);
  REQUIRE(list.entries()[1].address == 0x300);
}

TEST_CASE("VdEnableHDCP: sem HDMI 4 sempre; com HDMI desligar 0, ligar 4",
          "[hdcp]") {
  REQUIRE(HdcpEnableStatus(false, false) == 4);
  REQUIRE(HdcpEnableStatus(false, true) == 4);
  REQUIRE(HdcpEnableStatus(true, false) == 0);
  REQUIRE(HdcpEnableStatus(true, true) == 4);
}

}  // namespace
