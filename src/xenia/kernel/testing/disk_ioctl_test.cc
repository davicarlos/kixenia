/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/disk_ioctl.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("NtDeviceIoControlFile: geometria devolve 8 bytes", "[ioctl]") {
  auto r = DiskIoctlStatus(0x70000, 8);
  REQUIRE(r.status == 0);
  REQUIRE(r.information == 8);
  REQUIRE(DiskIoctlStatus(0x70000, 64).information == 8);
}

TEST_CASE("NtDeviceIoControlFile: partição devolve 16 bytes", "[ioctl]") {
  auto r = DiskIoctlStatus(0x74004, 16);
  REQUIRE(r.status == 0);
  REQUIRE(r.information == 16);
}

TEST_CASE("NtDeviceIoControlFile: saída pequena dá INVALID_PARAMETER",
          "[ioctl]") {
  REQUIRE(DiskIoctlStatus(0x70000, 7).status == 0xC000000D);
  REQUIRE(DiskIoctlStatus(0x74004, 15).status == 0xC000000D);
  REQUIRE(DiskIoctlStatus(0x74004, 15).information == 0);
}

TEST_CASE("NtDeviceIoControlFile: IOCTL desconhecida dá INVALID_DEVICE_REQUEST",
          "[ioctl]") {
  REQUIRE(DiskIoctlStatus(0x2D0800, 64).status == 0xC0000010);
}

}  // namespace
