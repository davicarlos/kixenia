/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2015 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_XAM_APPS_XGI_APP_H_
#define XENIA_KERNEL_XAM_APPS_XGI_APP_H_

#include <cstdint>
#include <utility>
#include <vector>

#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/xam/app_manager.h"

namespace xe {
namespace kernel {
namespace xam {
namespace apps {

// Gives the running title's avatar awards to the users in |awards| (pairs of
// user index and award id), as XUserAwardAvatarAssets does: each user's
// profile records them, then the awards' items are installed once.
void AwardAvatarAssets(
    KernelState* kernel_state,
    const std::vector<std::pair<uint32_t, uint32_t>>& awards);

class XgiApp : public App {
 public:
  explicit XgiApp(KernelState* kernel_state);

  X_HRESULT DispatchMessageSync(uint32_t message, uint32_t buffer_ptr,
                                uint32_t buffer_length) override;
};

}  // namespace apps
}  // namespace xam
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_XAM_APPS_XGI_APP_H_
