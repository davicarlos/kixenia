/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/socket_params.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("NetDll_socket: tipo 0 vem do protocolo", "[socket]") {
  auto udp = NormalizeSocketParams(2, 0, 17);
  REQUIRE(udp.error == 0);
  REQUIRE(udp.type == kSocketDatagram);
  auto vdp = NormalizeSocketParams(2, 0, 254);
  REQUIRE(vdp.type == kSocketDatagram);
  auto tcp = NormalizeSocketParams(2, 0, 6);
  REQUIRE(tcp.error == 0);
  REQUIRE(tcp.type == kSocketStream);
}

TEST_CASE("NetDll_socket: protocolo 0 vem do tipo", "[socket]") {
  REQUIRE(NormalizeSocketParams(2, 2, 0).protocol == kProtoUdp);
  REQUIRE(NormalizeSocketParams(2, 1, 0).protocol == kProtoTcp);
  auto both = NormalizeSocketParams(0, 0, 0);
  REQUIRE(both.error == 0);
  REQUIRE(both.type == kSocketStream);
  REQUIRE(both.protocol == kProtoTcp);
  REQUIRE(both.af == 2);
}

TEST_CASE("NetDll_socket: erros do 17559", "[socket]") {
  REQUIRE(NormalizeSocketParams(23, 1, 6).error == 10047);
  REQUIRE(NormalizeSocketParams(2, 3, 6).error == 10044);
  REQUIRE(NormalizeSocketParams(2, 1, 99).error == 10043);
  REQUIRE(NormalizeSocketParams(2, 1, 17).error == 10043);
  REQUIRE(NormalizeSocketParams(2, 2, 6).error == 10043);
}

}  // namespace
