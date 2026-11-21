/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/base/mutex.h"
#include "xenia/base/platform.h"

#if XE_PLATFORM_LINUX == 1 && XE_ENABLE_FAST_LINUX_MUTEX == 1

#include <pthread.h>

#include <thread>

namespace xe {
namespace test {

// The guest scheduler's no-progress report names the host thread that holds
// the global critical region, to tell what a stalled fiber is waiting behind.
TEST_CASE("global_critical_region::owner_thread names the holder", "[mutex]") {
  const uint64_t self = static_cast<uint64_t>(pthread_self());

  SECTION("nobody holds it") {
    REQUIRE(global_critical_region::owner_thread() == 0);
  }

  SECTION("the thread that acquired it is the owner, from any thread") {
    {
      auto lock = global_critical_region::Acquire();
      REQUIRE(global_critical_region::owner_thread() == self);
      REQUIRE(global_critical_region::is_held_by_current_thread());

      uint64_t seen = 0;
      bool held_there = true;
      std::thread other([&]() {
        seen = global_critical_region::owner_thread();
        held_there = global_critical_region::is_held_by_current_thread();
      });
      other.join();
      REQUIRE(seen == self);
      REQUIRE_FALSE(held_there);
    }
    REQUIRE(global_critical_region::owner_thread() == 0);
  }

  SECTION("a recursive acquire keeps the owner until the last release") {
    {
      auto outer = global_critical_region::Acquire();
      {
        auto inner = global_critical_region::Acquire();
        REQUIRE(global_critical_region::owner_thread() == self);
      }
      REQUIRE(global_critical_region::owner_thread() == self);
    }
    REQUIRE(global_critical_region::owner_thread() == 0);
  }
}

}  // namespace test
}  // namespace xe

#endif  // XE_PLATFORM_LINUX == 1 && XE_ENABLE_FAST_LINUX_MUTEX == 1
