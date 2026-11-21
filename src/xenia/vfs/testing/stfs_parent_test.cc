/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/vfs/stfs_parent.h"

namespace xe::vfs::test {

TEST_CASE("ResolveStfsParent finds the root and earlier entries", "[stfs]") {
  auto root = ResolveStfsParent(0xFFFF, 0);
  REQUIRE(root.valid);
  REQUIRE(root.root);

  auto earlier = ResolveStfsParent(2, 3);
  REQUIRE(earlier.valid);
  REQUIRE_FALSE(earlier.root);
  REQUIRE(earlier.index == 2);
}

TEST_CASE("ResolveStfsParent refuses a position that isn't there", "[stfs]") {
  // The first entry of a package naming entry 0, with none read yet.
  REQUIRE_FALSE(ResolveStfsParent(0, 0).valid);
  // A forward reference, and the exact limit.
  REQUIRE_FALSE(ResolveStfsParent(5, 3).valid);
  REQUIRE_FALSE(ResolveStfsParent(3, 3).valid);
  REQUIRE_FALSE(ResolveStfsParent(0xFFFE, 100).valid);
}

}  // namespace xe::vfs::test
