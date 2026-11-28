/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include <vector>

#include "xenia/kernel/util/kinect_startup.h"

namespace {

using namespace xe::kernel::util::kinect_startup;

TEST_CASE("Kinect startup: the ready bit of GM 0x8D", "[kinectstartup]") {
  std::vector<uint8_t> reply(18, 0);
  REQUIRE(ParseStatusReply(reply.data(), 18) == StatusReply::kNotReady);
  // The first data word is little-endian: bit 0x80000 is bit 3 of its third
  // byte, after the 2-byte status.
  reply[2 + 2] = 0x08;
  REQUIRE(ParseStatusReply(reply.data(), 18) == StatusReply::kReady);
  // Other bits don't count.
  reply[2 + 2] = 0xF7;
  reply[2 + 0] = 0xFF;
  REQUIRE(ParseStatusReply(reply.data(), 18) == StatusReply::kNotReady);
  // Too short for the parser: a failure, retried.
  reply[2 + 2] = 0x08;
  REQUIRE(ParseStatusReply(reply.data(), 17) == StatusReply::kFailed);
}

TEST_CASE("Kinect startup: GM 0x80 picks the color register set",
          "[kinectstartup]") {
  std::vector<uint8_t> reply(16, 0);
  reply[2 + 4] = 4;
  REQUIRE(ColorImplementation(reply.data(), 16) == 4);
  reply[2 + 4] = 2;
  reply[2 + 5] = 0;
  REQUIRE(ColorImplementation(reply.data(), 16) == 2);
  REQUIRE(ColorImplementation(reply.data(), 15) == 0);
}

TEST_CASE("Kinect startup: four sends per step", "[kinectstartup]") {
  REQUIRE(kStepAttempts == 4);
  REQUIRE(kStatusPollMs == 800);
}

}  // namespace
