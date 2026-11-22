/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Emulator. All rights reserved.                        *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/xam/apps/xlrc_app.h"

#include "xenia/base/logging.h"
#include "xenia/base/memory.h"

namespace xe {
namespace kernel {
namespace xam {
namespace apps {

XlrcApp::XlrcApp(KernelState* kernel_state) : App(kernel_state, 0xF1) {}

// Read in xam 17559: the handler 0x8198B8F0 sends 0x800001 to 0x800005 to the
// functions at 0x8198BF78, 0x8198BA50, 0x8198BAA0, 0x8198BAF0 and 0x8198BB40.
// Only 0x800002 is known here: it asks 0x8168AF28, which is bit 2 of the
// halfword at 0x8E03860A (in the page the kernel keeps zeroed here), and with
// that clear fails with E_FAIL (0x80004005) when the buffer's first word is 0.
// With that word not 0, it goes on into 0x81A32C10, which wasn't read: left
// undefined, like the other messages.
X_HRESULT XlrcApp::DispatchMessageSync(uint32_t message, uint32_t buffer_ptr,
                                       uint32_t buffer_length) {
  if (message == 0x00800002 && buffer_ptr && buffer_length >= 4) {
    const uint32_t first_word = xe::load_and_swap<uint32_t>(
        kernel_state_->memory()->TranslateVirtual(buffer_ptr));
    if (first_word == 0) {
      return X_E_FAIL;
    }
  }
  return X_E_NOTFOUND;
}

}  // namespace apps
}  // namespace xam
}  // namespace kernel
}  // namespace xe
