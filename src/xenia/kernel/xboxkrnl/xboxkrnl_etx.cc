/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <array>
#include <atomic>
#include <cstring>
#include <mutex>

#include "xenia/base/logging.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_private.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_threading.h"
#include "xenia/xbox.h"

namespace xe {
namespace kernel {
namespace xboxkrnl {

// EtxProducer*: an event tracing producer (Etx, with the Xwpp variants, is the
// kernel's tracing interface). Titles register a producer, log events to it
// and unregister it; with no trace consumer attached, nothing is recorded.
//
// What is known comes from the call sites in Dance Central 3 (373307D9), not
// from documentation: EtxProducerRegister is called with six arguments, the
// last of which is a pointer to memory in the title's own object, with 64
// passed just before it (r7), and EtxProducerUnregister is later called with
// that same pointer. Register and Unregister fill and clear that block as the
// 17559 kernel does (below); EtxProducerLog is a stub that returns success.
// Each logs its first call only.
static void LogFirstEtxCall(std::atomic<bool>& logged, const char* name,
                            uint32_t arg0, uint32_t arg1) {
  if (!logged.exchange(true)) {
    XELOGW(
        "{}: tracing is not recorded (r3={:08X}, r4={:08X}); returns "
        "success and later calls aren't logged",
        name, arg0, arg1);
  }
}

// Kernel 17559, 0x80062B30: the registration block (r8, r7 bytes) is zeroed
// and filled in: +0 size, +4 flags & 0xFFFF0000 (bit 0 for a title process),
// +16 event table, +20 event count, +24 slot index in the top 10 bits, +28
// producer id. Without 0x00020000 in the flags, 8 bytes at +28 of each
// 44-byte table entry are zeroed. +8 (enable mask) stays 0 with no consumers
// (0x80062AD0). Up to 128 producers. Nothing is recorded, so the global slot
// table is kept here only to hand out the same indices.
static std::mutex etx_producer_mutex;
static std::array<uint32_t, 128> etx_producer_slots = {};
static uint32_t etx_producer_hint = 0;

void ForgetEtxProducers() {
  std::lock_guard<std::mutex> lock(etx_producer_mutex);
  etx_producer_slots.fill(0);
  etx_producer_hint = 0;
}

dword_result_t EtxProducerRegister_entry(dword_t producer_id,
                                         lpvoid_t event_table,
                                         dword_t event_count, dword_t flags,
                                         dword_t block_size, lpvoid_t block,
                                         const ppc_context_t& ctx) {
  static std::atomic<bool> logged = false;
  LogFirstEtxCall(logged, "EtxProducerRegister", producer_id,
                  event_table.guest_address());
  if (!block || (event_count && !event_table)) {
    return X_STATUS_INVALID_PARAMETER;  // the console would fault
  }
  std::memset(block, 0, block_size);
  if (block_size < 64) {
    return X_STATUS_INVALID_PARAMETER;
  }
  auto block_words = block.as_array<uint32_t>();
  uint32_t block_flags = flags & 0xFFFF0000;
  block_words[0] = block_size.value();
  block_words[7] = producer_id.value();
  if (!(block_flags & 0x00020000)) {
    for (uint32_t i = 0; i < event_count; ++i) {
      std::memset(event_table.as<uint8_t*>() + i * 44 + 28, 0, 8);
    }
  }
  block_words[4] = event_table.guest_address();
  block_words[5] = event_count.value();
  if (xeKeGetCurrentProcessType(ctx) == 1) {
    block_flags |= 1;
  }
  block_words[1] = block_flags;

  std::lock_guard<std::mutex> lock(etx_producer_mutex);
  uint32_t slot = etx_producer_hint;
  while (etx_producer_slots[slot]) {
    slot = (slot + 1) % etx_producer_slots.size();
    if (slot == etx_producer_hint) {
      std::memset(block, 0, block_size);
      return 0x8000001A;  // STATUS_NO_MORE_ENTRIES
    }
  }
  etx_producer_slots[slot] = block.guest_address();
  etx_producer_hint = (slot + 1) % etx_producer_slots.size();
  block_words[6] = (block_words[6] & 0x003FFFFF) | (slot << 22);
  return X_STATUS_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(EtxProducerRegister, kDebug, kImplemented);

// Kernel 17559, 0x80062F60: a block whose size (+0) is under 64 fails;
// otherwise the slot is released and the block zeroed.
dword_result_t EtxProducerUnregister_entry(lpvoid_t block) {
  static std::atomic<bool> logged = false;
  LogFirstEtxCall(logged, "EtxProducerUnregister", block.guest_address(), 0);
  if (!block) {
    return X_STATUS_INVALID_PARAMETER;  // the console would fault
  }
  auto block_words = block.as_array<uint32_t>();
  uint32_t block_size = block_words[0];
  if (block_size < 64) {
    return X_STATUS_INVALID_PARAMETER;
  }
  {
    std::lock_guard<std::mutex> lock(etx_producer_mutex);
    uint32_t slot = block_words[6] >> 22;
    if (slot < etx_producer_slots.size() &&
        etx_producer_slots[slot] == block.guest_address()) {
      etx_producer_slots[slot] = 0;
    }
  }
  std::memset(block, 0, block_size);
  return X_STATUS_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(EtxProducerUnregister, kDebug, kImplemented);

dword_result_t EtxProducerLog_entry(dword_t arg0, dword_t arg1) {
  static std::atomic<bool> logged = false;
  LogFirstEtxCall(logged, "EtxProducerLog", arg0, arg1);
  return X_STATUS_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(EtxProducerLog, kDebug, kStub);

}  // namespace xboxkrnl
}  // namespace kernel
}  // namespace xe

DECLARE_XBOXKRNL_EMPTY_REGISTER_EXPORTS(Etx);
