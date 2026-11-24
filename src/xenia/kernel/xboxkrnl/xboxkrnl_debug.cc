/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <bit>
#include <cstring>
#include <vector>

#include "xenia/base/debugging.h"
#include "xenia/base/logging.h"
#include "xenia/cpu/processor.h"
#include "xenia/cpu/xex_module.h"
#include "xenia/emulator.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/util/pdata_lookup.h"
#include "xenia/kernel/util/seh_dispatch.h"
#include "xenia/kernel/util/seh_dispatch_exception.h"
#include "xenia/kernel/util/seh_rtl_unwind.h"
#include "xenia/kernel/util/context_capture.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_private.h"
#include "xenia/kernel/xthread.h"
#include "xenia/ui/imgui_dialog.h"
#include "xenia/ui/imgui_drawer.h"
#include "xenia/ui/window.h"
#include "xenia/ui/windowed_app_context.h"

namespace xe {
namespace kernel {
namespace xboxkrnl {

void DbgBreakPoint_entry() { xe::debugging::Break(); }
DECLARE_XBOXKRNL_EXPORT2(DbgBreakPoint, kDebug, kStub, kImportant);

// https://msdn.microsoft.com/en-us/library/xcb2z8hs.aspx
typedef struct {
  xe::be<uint32_t> type;
  xe::be<uint32_t> name_ptr;
  xe::be<uint32_t> thread_id;
  xe::be<uint32_t> flags;
} X_THREADNAME_INFO;
static_assert_size(X_THREADNAME_INFO, 0x10);

void HandleSetThreadName(pointer_t<X_EXCEPTION_RECORD> record) {
  // SetThreadName. FFS.
  // https://msdn.microsoft.com/en-us/library/xcb2z8hs.aspx

  // TODO(benvanik): check record->number_parameters to make sure it's a
  // correct size.
  auto thread_info =
      reinterpret_cast<X_THREADNAME_INFO*>(&record->exception_information[0]);

  assert_true(thread_info->type == 0x1000);

  if (!thread_info->name_ptr) {
    XELOGD("SetThreadName called with null name_ptr");
    return;
  }

  // 4D5307D6 (and its demo) has a bug where it ends up passing freed memory for
  // the name, so at the point of SetThreadName it's filled with junk.

  // TODO(gibbed): cvar for thread name encoding for conversion, some games use
  // SJIS and there's no way to automatically know this.
  auto name = std::string(
      kernel_memory()->TranslateVirtual<const char*>(thread_info->name_ptr));
  std::ranges::replace_if(name, [](auto c) { return c < 32 || c > 127; }, '?');

  object_ref<XThread> thread;
  if (thread_info->thread_id == -1) {
    // Current thread.
    thread = retain_object(XThread::GetCurrentThread());
  } else {
    // Lookup thread by ID.
    thread = kernel_state()->GetThreadByID(thread_info->thread_id);
  }

  if (thread) {
    XELOGD("SetThreadName({}, {})", thread->thread_id(), name);
    thread->set_name(name);
  }

  // TODO(benvanik): unwinding required here?
}

typedef struct {
  xe::be<int32_t> mdisp;
  xe::be<int32_t> pdisp;
  xe::be<int32_t> vdisp;
} x_PMD;

typedef struct {
  xe::be<uint32_t> properties;
  xe::be<uint32_t> type_ptr;
  x_PMD this_displacement;
  xe::be<int32_t> size_or_offset;
  xe::be<uint32_t> copy_function_ptr;
} x_s__CatchableType;

typedef struct {
  xe::be<int32_t> number_catchable_types;
  xe::be<uint32_t> catchable_type_ptrs[1];
} x_s__CatchableTypeArray;

typedef struct {
  xe::be<uint32_t> attributes;
  xe::be<uint32_t> unwind_ptr;
  xe::be<uint32_t> forward_compat_ptr;
  xe::be<uint32_t> catchable_type_array_ptr;
} x_s__ThrowInfo;

// MSVC RTTI type descriptor, the mangled name follows the two pointers.
typedef struct {
  xe::be<uint32_t> vftable_ptr;
  xe::be<uint32_t> spare_ptr;
  char name[1];
} x_TypeDescriptor;

// The C++ EH tables a __CxxFrameHandler frame points at.
typedef struct {
  xe::be<uint32_t> magic_number;
  xe::be<int32_t> max_state;
  xe::be<uint32_t> unwind_map_ptr;
  xe::be<int32_t> try_block_count;
  xe::be<uint32_t> try_block_map_ptr;
  xe::be<int32_t> ip_map_entry_count;
  xe::be<uint32_t> ip_to_state_map_ptr;
} x_FuncInfo;

typedef struct {
  xe::be<int32_t> try_low;
  xe::be<int32_t> try_high;
  xe::be<int32_t> catch_high;
  xe::be<int32_t> catch_count;
  xe::be<uint32_t> handler_array_ptr;
} x_TryBlockMapEntry;

typedef struct {
  xe::be<uint32_t> adjectives;
  xe::be<uint32_t> type_ptr;
  xe::be<int32_t> catch_object_displacement;
  xe::be<uint32_t> handler_address;
} x_HandlerType;

typedef struct {
  xe::be<uint32_t> ip;
  xe::be<int32_t> state;
} x_IpToStateMapEntry;

// True when every page of [address, address + size) is mapped and readable.
static bool IsGuestRangeReadable(uint32_t address, uint32_t size) {
  if (!address || !size || address > 0xFFFFFFFFu - (size - 1)) {
    return false;
  }
  auto* memory = kernel_memory();
  const uint32_t last_page = (address + size - 1) & ~uint32_t(0xFFF);
  for (uint32_t page = address & ~uint32_t(0xFFF);; page += 0x1000) {
    auto* heap = memory->LookupHeap(page);
    uint32_t protect = 0;
    if (!heap || !heap->QueryProtect(page, &protect) ||
        !(protect & kMemoryProtectRead)) {
      return false;
    }
    if (page == last_page) {
      return true;
    }
  }
}

static uint32_t ReadGuestWord(uint32_t address) {
  return *kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(address);
}

// Reads a NUL terminated guest string, stopping at the first unreadable page.
static std::string ReadGuestString(uint32_t address, uint32_t max_length) {
  std::string value;
  while (value.size() < max_length) {
    uint32_t chunk = 0x1000 - (address & 0xFFF);
    const uint32_t remaining = max_length - static_cast<uint32_t>(value.size());
    if (chunk > remaining) {
      chunk = remaining;
    }
    if (!IsGuestRangeReadable(address, chunk)) {
      break;
    }
    auto* host = kernel_memory()->TranslateVirtual<const char*>(address);
    uint32_t length = 0;
    while (length < chunk && host[length]) {
      ++length;
    }
    value.append(host, length);
    if (length < chunk) {
      break;
    }
    address += chunk;
  }
  std::ranges::replace_if(value, [](auto c) { return c < 32 || c > 127; }, '?');
  return value;
}

// Reads the mangled name out of an RTTI type descriptor.
static std::string ReadGuestTypeName(uint32_t descriptor_ptr) {
  if (!IsGuestRangeReadable(descriptor_ptr, sizeof(x_TypeDescriptor))) {
    return {};
  }
  return ReadGuestString(descriptor_ptr + offsetof(x_TypeDescriptor, name),
                         256);
}

// Describes the try blocks and catch types a frame declares.
// Returns nothing unless the handler data is a FuncInfo, which rejects a plain
// __C_specific_handler scope table.
static std::string DescribeGuestFuncInfo(uint32_t func_info_ptr) {
  if (!IsGuestRangeReadable(func_info_ptr, sizeof(x_FuncInfo))) {
    return {};
  }
  auto* info = kernel_memory()->TranslateVirtual<x_FuncInfo*>(func_info_ptr);
  const uint32_t magic = info->magic_number;
  if (magic < 0x19930520 || magic > 0x19930522) {
    return {};
  }
  int32_t try_block_count = info->try_block_count;
  if (try_block_count > 16) {
    try_block_count = 16;
  }
  std::string text = fmt::format(
      "\n      func_info magic=0x{:08X} max_state={} try_blocks={}", magic,
      int32_t(info->max_state), int32_t(info->try_block_count));
  const uint32_t try_block_map_ptr = info->try_block_map_ptr;
  for (int32_t i = 0; i < try_block_count; ++i) {
    const uint32_t try_ptr =
        try_block_map_ptr + uint32_t(i) * uint32_t(sizeof(x_TryBlockMapEntry));
    if (!IsGuestRangeReadable(try_ptr, sizeof(x_TryBlockMapEntry))) {
      break;
    }
    auto* try_block =
        kernel_memory()->TranslateVirtual<x_TryBlockMapEntry*>(try_ptr);
    int32_t catch_count = try_block->catch_count;
    text.append(fmt::format(
        "\n      try[{}] low={} high={} catch_high={} catches={}", i,
        int32_t(try_block->try_low), int32_t(try_block->try_high),
        int32_t(try_block->catch_high), catch_count));
    if (catch_count > 16) {
      catch_count = 16;
    }
    const uint32_t handler_array_ptr = try_block->handler_array_ptr;
    for (int32_t j = 0; j < catch_count; ++j) {
      const uint32_t handler_ptr =
          handler_array_ptr + uint32_t(j) * uint32_t(sizeof(x_HandlerType));
      if (!IsGuestRangeReadable(handler_ptr, sizeof(x_HandlerType))) {
        break;
      }
      auto* handler =
          kernel_memory()->TranslateVirtual<x_HandlerType*>(handler_ptr);
      const uint32_t type_ptr = handler->type_ptr;
      text.append(fmt::format(
          "\n        catch {} adjectives=0x{:X} handler=0x{:08X}",
          type_ptr ? ReadGuestTypeName(type_ptr) : "...",
          uint32_t(handler->adjectives), uint32_t(handler->handler_address)));
    }
  }
  return text;
}

// Locates the .pdata of the module holding address, trimming its zero padding.
static const xe::be<uint32_t>* GetGuestPdata(uint32_t address,
                                             uint32_t* out_count) {
  auto* xex = dynamic_cast<xe::cpu::XexModule*>(
      kernel_state()->processor()->LookupModule(address));
  auto* section = xex ? xex->GetPESection(".pdata") : nullptr;
  if (!section || !IsGuestRangeReadable(section->address, section->raw_size)) {
    return nullptr;
  }
  auto* entries = kernel_memory()->TranslateVirtual<const xe::be<uint32_t>*>(
      section->address);
  uint32_t count = 0;
  while (count < section->raw_size / 8 && uint32_t(entries[count * 2]) != 0) {
    ++count;
  }
  *out_count = count;
  return entries;
}

// Finds the .pdata entry covering address. Entries are sorted by start.
static bool LookupGuestRuntimeFunction(uint32_t address, uint32_t* out_start,
                                       uint32_t* out_packed) {
  uint32_t count = 0;
  const auto* entries = GetGuestPdata(address, &count);
  if (!entries || !count) {
    return false;
  }
  uint32_t low = 0;
  uint32_t high = count;
  while (low < high) {
    const uint32_t middle = low + (high - low) / 2;
    if (entries[middle * 2] <= address) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  if (!low) {
    return false;
  }
  const uint32_t start = entries[(low - 1) * 2];
  const uint32_t packed = entries[(low - 1) * 2 + 1];
  // Gaps between functions carry no entry, so the nearest start below an
  // address does not have to be the one covering it.
  if (address - start >= ((packed >> 8) & 0x3FFFFF) * 4) {
    return false;
  }
  *out_start = start;
  *out_packed = packed;
  return true;
}

// RtlLookupFunctionEntry(pc) (kernel 1888, 0x8006EBE8): XexPcToFileHeader(pc)
// finds the image, RtlImageDirectoryEntryToData(base, 1, 3) its exception
// table (.pdata), and a binary search (FindPdataEntry) answers the guest
// address of the 8-byte entry covering pc, or 0 when there is none.
struct GuestPdataEntry {
  xe::be<uint32_t> begin;
  xe::be<uint32_t> word1;
};

dword_result_t RtlLookupFunctionEntry_entry(dword_t pc) {
  uint32_t count = 0;
  const auto* entries = GetGuestPdata(pc, &count);
  if (!entries || !count) {
    return 0;
  }
  const auto* table = reinterpret_cast<const GuestPdataEntry*>(entries);
  const int64_t index =
      xe::kernel::util::FindPdataEntry(table, count, pc.value());
  if (index < 0) {
    return 0;
  }
  return kernel_memory()->HostToGuestVirtual(table + index);
}
DECLARE_XBOXKRNL_EXPORT1(RtlLookupFunctionEntry, kDebug, kImplemented);

// ---- RtlUnwind -------------------------------------------------------------
// Wires util/seh_rtl_unwind.h (the core of the 1888 kernel's 0x8006F560) to the
// guest. The kernel first captures its own context and unwinds the wrapper's
// frame; here the host export already runs on the caller's registers, so the
// walk starts at the call site (lr - 4) with the guest registers as the
// CONTEXT. The jump at the end follows ApplyCppDispatch: lr is pointed at the
// target so the import thunk lands there on the way out, which strands the
// host JIT frames in between and doesn't restore lr itself (a function's
// epilogue reloads it from its frame).

static constexpr uint32_t kGuestContextSize = 2624;
static constexpr uint32_t kGuestExceptionRecordSize = 80;
static constexpr uint32_t kGuestDispatcherContextSize = 16;

static void StoreGuestWord(uint32_t address, uint32_t value) {
  xe::store_and_swap<uint32_t>(kernel_memory()->TranslateVirtual(address),
                               value);
}
static void StoreGuestQword(uint32_t address, uint64_t value) {
  xe::store_and_swap<uint64_t>(kernel_memory()->TranslateVirtual(address),
                               value);
}
static uint64_t LoadGuestQword(uint32_t address) {
  return xe::load_and_swap<uint64_t>(kernel_memory()->TranslateVirtual(address));
}

// CONTEXT layout (kernel 1888): iar +8, lr +12, gpr[n] +24+8n, cr +280,
// fpr[n] +296+8n.
static void WriteGuestContext(uint32_t address,
                              const xe::kernel::util::seh::UnwindContext& c) {
  std::memset(kernel_memory()->TranslateVirtual(address), 0, kGuestContextSize);
  StoreGuestWord(address + 8, c.iar);
  StoreGuestWord(address + 12, c.lr);
  for (uint32_t n = 0; n < 32; ++n) {
    StoreGuestQword(address + 24 + 8 * n, c.gpr[n]);
    StoreGuestQword(address + 296 + 8 * n, c.fpr[n]);
  }
  StoreGuestWord(address + 280, c.cr);
}
static void ReadGuestContext(uint32_t address,
                             xe::kernel::util::seh::UnwindContext* c) {
  c->iar = ReadGuestWord(address + 8);
  c->lr = ReadGuestWord(address + 12);
  for (uint32_t n = 0; n < 32; ++n) {
    c->gpr[n] = LoadGuestQword(address + 24 + 8 * n);
    c->fpr[n] = LoadGuestQword(address + 296 + 8 * n);
  }
  c->cr = ReadGuestWord(address + 280);
}

static bool GuestFindFunction(uint32_t pc,
                              xe::kernel::util::seh::FoundFunction* out) {
  uint32_t count = 0;
  const auto* entries = GetGuestPdata(pc, &count);
  if (!entries || !count) {
    return false;
  }
  const auto* table = reinterpret_cast<const GuestPdataEntry*>(entries);
  const int64_t index = xe::kernel::util::FindPdataEntry(table, count, pc);
  if (index < 0) {
    return false;
  }
  out->entry = {table[index].begin, table[index].word1};
  out->address = kernel_memory()->HostToGuestVirtual(table + index);
  return true;
}

// Unwinds from `ctx` (the registers at `control_pc`) to `target_frame`. On
// success points `context` (the running thread's) at the target and returns
// true; the caller returns through the import thunk, which jumps there.
static bool RunUnwindFrom(xe::kernel::util::seh::UnwindContext ctx,
                          uint32_t control_pc, uint32_t target_frame,
                          uint32_t target_ip, uint32_t er_ptr,
                          uint32_t return_value, PPCContext* context,
                          uint32_t* result_r3) {
  using namespace xe::kernel::util::seh;
  auto* thread = XThread::GetCurrentThread();
  if (!thread || !context) {
    return false;
  }
  const uint32_t saved_lr = uint32_t(context->lr);
  const uint64_t saved_r1 = context->r[1];

  ExceptionRecord er_in{};
  const ExceptionRecord* er_in_ptr = nullptr;
  if (er_ptr && IsGuestRangeReadable(er_ptr, kGuestExceptionRecordSize)) {
    er_in.code = ReadGuestWord(er_ptr);
    er_in.flags = ReadGuestWord(er_ptr + 4);
    er_in.address = ReadGuestWord(er_ptr + 12);
    er_in_ptr = &er_in;
  }

  UnwindMemory mem;
  mem.read_insn = [](uint32_t pc) { return ReadGuestWord(pc); };
  mem.read32 = [](uint32_t a) { return ReadGuestWord(a); };
  mem.read64 = [](uint32_t a) { return LoadGuestQword(a); };
  mem.lookup_function = [](uint32_t pc, xe::kernel::util::PdataEntry* e) {
    FoundFunction f;
    if (!GuestFindFunction(pc, &f)) return false;
    *e = f.entry;
    return true;
  };

  RtlUnwindEnv env;
  // Stack bounds as in the kernel (0x8006E830): the high and low words of the
  // KPCR at r13 + 0x70 and + 0x74.
  const uint32_t kpcr = uint32_t(context->r[13]);
  env.stack_high = ReadGuestWord(kpcr + 0x70);
  env.stack_low = ReadGuestWord(kpcr + 0x74);
  env.lookup = [](uint32_t pc, FoundFunction* out) {
    return GuestFindFunction(pc, out);
  };
  env.virtual_unwind = [&mem](uint32_t pc, const FoundFunction* found,
                              UnwindContext& c, uint32_t* next_pc,
                              bool* in_function, uint32_t* frame,
                              bool* wrote) {
    auto r = VirtualUnwind(pc, found ? &found->entry : nullptr, c, mem);
    if (r.status != VirtualUnwindStatus::kOk) {
      return false;
    }
    *next_pc = r.next_pc;
    *wrote = r.outputs_written;
    if (r.outputs_written) {
      *in_function = r.in_function;
      *frame = r.establisher_frame;
    }
    return true;
  };
  env.call_handler = [&](const ExceptionRecord& er, uint32_t frame,
                         UnwindContext& c, const DispatcherContext& dc) {
    const uint32_t handler = ReadGuestWord(dc.entry.begin - 8);
    if (!IsGuestRangeReadable(handler, 4)) {
      XELOGE("RtlUnwind: handler 0x{:08X} of frame 0x{:08X} is not code",
             handler, frame);
      return int32_t(1);
    }
    const uint32_t scratch = kernel_memory()->SystemHeapAlloc(
        kGuestExceptionRecordSize + kGuestDispatcherContextSize +
        kGuestContextSize);
    if (!scratch) {
      return int32_t(1);
    }
    const uint32_t er_addr = scratch;
    const uint32_t dc_addr = scratch + kGuestExceptionRecordSize;
    const uint32_t ctx_addr = dc_addr + kGuestDispatcherContextSize;
    std::memset(kernel_memory()->TranslateVirtual(er_addr), 0,
                kGuestExceptionRecordSize);
    StoreGuestWord(er_addr, er.code);
    StoreGuestWord(er_addr + 4, er.flags);
    StoreGuestWord(er_addr + 12, er.address);
    StoreGuestWord(dc_addr, dc.control_pc);
    StoreGuestWord(dc_addr + 4, dc.entry_address);
    StoreGuestWord(dc_addr + 8, dc.establisher_frame);
    StoreGuestWord(dc_addr + 12, ctx_addr);
    WriteGuestContext(ctx_addr, c);
    uint64_t args[4] = {er_addr, frame, ctx_addr, dc_addr};
    const uint64_t result = kernel_state()->processor()->Execute(
        thread->thread_state(), handler, args, 4);
    ReadGuestContext(ctx_addr, &c);
    kernel_memory()->SystemHeapFree(scratch);
    return int32_t(result);
  };
  env.raise_status = [](uint32_t status) {
    XELOGE("RtlUnwind: the kernel would raise 0x{:08X} here; not delivered",
           status);
  };

  const auto out = RtlUnwindCore(target_frame, target_ip, er_in_ptr,
                                 return_value, ctx, control_pc, env);
  // The handlers ran guest code on this context: put back what the import
  // thunk returns through.
  context->lr = saved_lr;
  context->r[1] = saved_r1;
  if (out.action == RtlUnwindAction::kContinueAtTarget) {
    for (uint32_t n = 0; n < 32; ++n) {
      context->r[n] = out.ctx.gpr[n];
      context->f[n] = std::bit_cast<double>(out.ctx.fpr[n]);
    }
    context->set_cr(out.ctx.cr);
    context->lr = out.ctx.iar;
    XELOGD("RtlUnwind: jumping to 0x{:08X} with sp=0x{:08X}", out.ctx.iar,
           uint32_t(out.ctx.gpr[1]));
    *result_r3 = uint32_t(out.ctx.gpr[3]);
    return true;
  }
  XELOGE("RtlUnwind: {}; returning without unwinding",
         out.action == RtlUnwindAction::kUnsupported
             ? "an unwind step is not supported"
             : "the target frame was not reached");
  return false;
}

dword_result_t RtlUnwind_entry(dword_t target_frame, dword_t target_ip,
                               dword_t exception_record,
                               dword_t return_value,
                               const ppc_context_t& context) {
  using xe::kernel::util::seh::UnwindContext;
  UnwindContext ctx{};
  for (uint32_t n = 0; n < 32; ++n) {
    ctx.gpr[n] = context->r[n];
    ctx.fpr[n] = std::bit_cast<uint64_t>(context->f[n]);
  }
  ctx.lr = uint32_t(context->lr);
  ctx.cr = uint32_t(context->cr());
  uint32_t r3 = 0;
  RunUnwindFrom(ctx, uint32_t(context->lr) - 4, target_frame, target_ip,
                exception_record, return_value, context, &r3);
  return r3;
}
DECLARE_XBOXKRNL_EXPORT1(RtlUnwind, kDebug, kSketchy);

// __C_specific_handler(ExceptionRecord, EstablisherFrame, ContextRecord,
// DispatcherContext) (kernel 1888, 0x8006FE98). [DispatcherContext+4] is the
// function's .pdata entry, [Begin - 4] a pointer to { count; scopes[] } and
// each scope is { Begin, End, Handler, JumpTarget }. A filter is called as
// handler(&{ExceptionRecord, ContextRecord}) with r12 = the establisher frame
// (the thunk at 0x800BCB54), a finalizer as handler(1) the same way.
dword_result_t __C_specific_handler_entry(dword_t er_ptr, dword_t frame,
                                        dword_t ctx_ptr, dword_t dc_ptr,
                                        const ppc_context_t& context) {
  using namespace xe::kernel::util::seh;
  auto* thread = XThread::GetCurrentThread();
  if (!thread || !IsGuestRangeReadable(er_ptr, 8) ||
      !IsGuestRangeReadable(dc_ptr, 16)) {
    return 1;
  }
  const uint32_t flags = ReadGuestWord(er_ptr + 4);
  const uint32_t control_pc = ReadGuestWord(dc_ptr);
  const uint32_t entry_ptr = ReadGuestWord(dc_ptr + 4);
  if (!IsGuestRangeReadable(entry_ptr, 4)) {
    return 1;
  }
  const uint32_t begin = ReadGuestWord(entry_ptr);
  const uint32_t table = ReadGuestWord(begin - 4);
  if (!IsGuestRangeReadable(table, 4)) {
    return 1;
  }
  const uint32_t count = ReadGuestWord(table);
  if (!count || count > 4096 || !IsGuestRangeReadable(table + 4, count * 16)) {
    return 1;
  }
  std::vector<ScopeEntry> scopes;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t e = table + 4 + 16 * i;
    scopes.push_back({ReadGuestWord(e), ReadGuestWord(e + 4),
                      ReadGuestWord(e + 8), ReadGuestWord(e + 12)});
  }
  const uint32_t target_ip =
      IsGuestRangeReadable(ctx_ptr, 12) ? ReadGuestWord(ctx_ptr + 8) : 0;

  const uint32_t saved_lr = uint32_t(context->lr);
  const uint64_t saved_r1 = context->r[1];
  auto call_handler = [&](uint32_t handler, uint64_t r3) -> int32_t {
    if (!IsGuestRangeReadable(handler, 4)) {
      XELOGE("__C_specific_handler: handler 0x{:08X} is not code", handler);
      return 0;
    }
    context->r[12] = frame.value();
    uint64_t args[1] = {r3};
    const uint64_t result = kernel_state()->processor()->Execute(
        thread->thread_state(), handler, args, 1);
    context->lr = saved_lr;
    context->r[1] = saved_r1;
    return int32_t(result);
  };

  DispatchCallbacks cb;
  cb.run_filter = [&](const ScopeEntry& e) {
    const uint32_t ptrs = kernel_memory()->SystemHeapAlloc(8);
    if (!ptrs) return int32_t(0);
    StoreGuestWord(ptrs, er_ptr.value());
    StoreGuestWord(ptrs + 4, ctx_ptr.value());
    const int32_t r = call_handler(e.handler, ptrs);
    kernel_memory()->SystemHeapFree(ptrs);
    return r;
  };
  cb.run_finalizer = [&](const ScopeEntry& e) { call_handler(e.handler, 1); };
  cb.unwind_to = [&](const ScopeEntry& e) {
    // The kernel's own capture walks its frames up to the faulting context;
    // here the walk starts from the ContextRecord itself.
    UnwindContext uc{};
    if (!IsGuestRangeReadable(ctx_ptr, kGuestContextSize)) return false;
    ReadGuestContext(ctx_ptr, &uc);
    uint32_t r3 = 0;
    const bool jumped = RunUnwindFrom(uc, uc.iar, frame.value(), e.jump_target,
                                      er_ptr.value(),
                                      ReadGuestWord(er_ptr.value()), context,
                                      &r3);
    return jumped;
  };

  const auto result = DispatchScopes(scopes, control_pc, flags, target_ip, cb);
  if (result.control_pc_changed) {
    StoreGuestWord(dc_ptr, result.new_control_pc);
  }
  return uint32_t(result.disposition);
}
DECLARE_XBOXKRNL_EXPORT1(__C_specific_handler, kDebug, kSketchy);

// Walks the back chain, annotating each frame with its .pdata entry.
// A frame holds its entry sp in the back chain word and its saved lr 8 bytes
// below that. The packed word is logged raw so the decode stays checkable.
static std::string GetGuestBacktrace(PPCContext* context) {
  std::string trace;
  uint32_t sp = static_cast<uint32_t>(context->r[1]);
  uint32_t lr = static_cast<uint32_t>(context->lr);
  for (int frame = 0; frame < 24; ++frame) {
    trace.append(
        fmt::format("\n  #{:<2} lr=0x{:08X} sp=0x{:08X}", frame, lr, sp));
    uint32_t start = 0;
    uint32_t packed = 0;
    // See GuestFrame for why this steps back a byte.
    if (LookupGuestRuntimeFunction(lr ? lr - 1 : lr, &start, &packed)) {
      trace.append(fmt::format(
          " fn=0x{:08X} pdata=0x{:08X} prolog={} length={} eh={}", start,
          packed, packed & 0xFF, (packed >> 8) & 0x3FFFFF, packed >> 31));
      // The handler and its data sit in the two words ahead of the prolog.
      if ((packed >> 31) && IsGuestRangeReadable(start - 8, 8)) {
        auto* words =
            kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(start - 8);
        trace.append(fmt::format(" handler=0x{:08X} handler_data=0x{:08X}",
                                 uint32_t(words[0]), uint32_t(words[1])));
        trace.append(DescribeGuestFuncInfo(words[1]));
      }
    }
    if (!IsGuestRangeReadable(sp, 4)) {
      break;
    }
    uint32_t caller_sp =
        *kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(sp);
    if (caller_sp <= sp || !IsGuestRangeReadable(caller_sp - 8, 4)) {
      break;
    }
    lr = *kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(caller_sp - 8);
    sp = caller_sp;
  }
  return trace;
}

// Dumps guest stack words. The nonvolatile registers each frame saved are gone
// from the context by the time the throw lands, but they are still down here.
static std::string GetGuestStackDump(uint32_t sp, uint32_t word_count) {
  std::string dump;
  for (uint32_t i = 0; i < word_count; ++i) {
    const uint32_t address = sp + i * 4;
    if (!IsGuestRangeReadable(address, 4)) {
      break;
    }
    if (!(i % 8)) {
      dump.append(fmt::format("\n  {:08X}:", address));
    }
    dump.append(fmt::format(
        " {:08X}",
        uint32_t(
            *kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(address))));
  }
  return dump;
}

// Dumps what each distinct pointer on the dumped stack refers to.
// The objects a frame was working on live off the stack, not on it.
static std::string GetGuestPointerDump(uint32_t sp, uint32_t word_count) {
  const uint32_t stack_end = sp + word_count * 4;
  std::vector<uint32_t> seen;
  std::string dump;
  for (uint32_t i = 0; i < word_count && seen.size() < 32; ++i) {
    const uint32_t address = sp + i * 4;
    if (!IsGuestRangeReadable(address, 4)) {
      break;
    }
    const uint32_t target =
        *kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(address);
    // The stack itself is already dumped above.
    if ((target >= sp && target < stack_end) ||
        !IsGuestRangeReadable(target, 32) ||
        std::find(seen.begin(), seen.end(), target) != seen.end()) {
      continue;
    }
    seen.push_back(target);
    dump.append(fmt::format("\n  {:08X}:", target));
    for (uint32_t word = 0; word < 8; ++word) {
      dump.append(fmt::format(
          " {:08X}",
          uint32_t(*kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(
              target + word * 4))));
    }
  }
  return dump;
}

// One frame of the guest call chain.
// pc is where the frame resumes, always a return address, so it is looked up
// at pc - 1. A call ending a noreturn function returns onto the next function.
struct GuestFrame {
  uint32_t pc;
  uint32_t sp;
  uint32_t entry_sp;
  uint32_t function;
  uint32_t packed;
};

// Walks the back chain. False means it ran out of readable stack, leaving the
// last frame with no entry_sp and no way to unwind through it.
static bool WalkGuestFrames(PPCContext* context,
                            std::vector<GuestFrame>* out_frames) {
  uint32_t sp = static_cast<uint32_t>(context->r[1]);
  uint32_t pc = static_cast<uint32_t>(context->lr);
  for (int i = 0; i < 24; ++i) {
    GuestFrame frame = {};
    frame.pc = pc;
    frame.sp = sp;
    LookupGuestRuntimeFunction(pc ? pc - 1 : pc, &frame.function,
                               &frame.packed);
    if (!IsGuestRangeReadable(sp, 4)) {
      out_frames->push_back(frame);
      return false;
    }
    const uint32_t caller_sp = ReadGuestWord(sp);
    if (caller_sp <= sp || !IsGuestRangeReadable(caller_sp - 8, 4)) {
      out_frames->push_back(frame);
      return false;
    }
    frame.entry_sp = caller_sp;
    out_frames->push_back(frame);
    pc = ReadGuestWord(caller_sp - 8);
    sp = caller_sp;
  }
  return true;
}

// Undoes one frame's prolog, reloading the registers it saved on entry.
// Undoing frames outward leaves the context holding the state of the frame past
// the last one undone. A null context validates without writing anything.
// Bails on any prolog form but the plain stores, a save helper call included.
static bool UnwindGuestFrame(const GuestFrame& frame, PPCContext* context) {
  if (!frame.entry_sp || !frame.function) {
    return false;
  }
  uint32_t sp = frame.entry_sp;
  const uint32_t prolog_length = frame.packed & 0xFF;
  for (uint32_t i = 0; i < prolog_length; ++i) {
    const uint32_t address = frame.function + i * 4;
    if (!IsGuestRangeReadable(address, 4)) {
      return false;
    }
    const uint32_t instruction = ReadGuestWord(address);
    if (instruction == 0x7D8802A6) {  // mflr r12
      continue;
    }
    const uint32_t opcode = instruction >> 26;
    const uint32_t rs = (instruction >> 21) & 31;
    const uint32_t ra = (instruction >> 16) & 31;
    const int32_t displacement = static_cast<int16_t>(instruction & 0xFFFF);
    if (opcode == 37) {  // stwu r1, d(r1), the frame allocation
      if (ra != 1 || rs != 1) {
        return false;
      }
      sp += displacement;
      continue;
    }
    if (ra != 1) {
      return false;
    }
    if (opcode == 36) {  // stw rS, d(r1)
      const uint32_t at = sp + displacement;
      if (rs >= 13) {
        if (!IsGuestRangeReadable(at, 4)) {
          return false;
        }
        if (context) {
          context->r[rs] = ReadGuestWord(at);
        }
      }
      continue;
    }
    if (opcode == 62 && !(instruction & 3)) {  // std rS, ds(r1)
      const uint32_t at = sp + (displacement & ~int32_t(3));
      if (rs >= 13) {
        if (!IsGuestRangeReadable(at, 8)) {
          return false;
        }
        if (context) {
          context->r[rs] =
              (uint64_t(ReadGuestWord(at)) << 32) | ReadGuestWord(at + 4);
        }
      }
      continue;
    }
    if (opcode == 54) {  // stfd frS, d(r1)
      const uint32_t at = sp + displacement;
      if (rs >= 14) {
        if (!IsGuestRangeReadable(at, 8)) {
          return false;
        }
        if (context) {
          const uint64_t bits =
              (uint64_t(ReadGuestWord(at)) << 32) | ReadGuestWord(at + 4);
          std::memcpy(&context->f[rs], &bits, sizeof(bits));
        }
      }
      continue;
    }
    return false;
  }
  return true;
}

// Finds the catch(...) covering the call a frame is suspended at.
// Only an ellipsis handler is accepted, matching a thrown type against the
// catchable types would be a second step.
static bool FindGuestCatchAll(uint32_t func_info_ptr, uint32_t return_address,
                              uint32_t* out_handler, std::string* out_reason) {
  if (!IsGuestRangeReadable(func_info_ptr, sizeof(x_FuncInfo))) {
    *out_reason = "handler data is unreadable";
    return false;
  }
  auto* info = kernel_memory()->TranslateVirtual<x_FuncInfo*>(func_info_ptr);
  const uint32_t magic = info->magic_number;
  if (magic < 0x19930520 || magic > 0x19930522) {
    *out_reason = "handler data is not a FuncInfo";
    return false;
  }
  // The map is sorted by ip and each entry opens a state, so the last entry at
  // or below the call gives the state it was made in. Step back off the return
  // address, a state can begin on the instruction after the call.
  const uint32_t pc = return_address ? return_address - 1 : return_address;
  int32_t state = -1;
  int32_t ip_map_entry_count = info->ip_map_entry_count;
  if (ip_map_entry_count > 4096) {
    ip_map_entry_count = 4096;
  }
  const uint32_t ip_to_state_map_ptr = info->ip_to_state_map_ptr;
  for (int32_t i = 0; i < ip_map_entry_count; ++i) {
    const uint32_t at = ip_to_state_map_ptr +
                        uint32_t(i) * uint32_t(sizeof(x_IpToStateMapEntry));
    if (!IsGuestRangeReadable(at, sizeof(x_IpToStateMapEntry))) {
      break;
    }
    auto* entry = kernel_memory()->TranslateVirtual<x_IpToStateMapEntry*>(at);
    if (uint32_t(entry->ip) > pc) {
      break;
    }
    state = entry->state;
  }
  if (state < 0) {
    *out_reason = "no state covers the resume pc";
    return false;
  }
  int32_t try_block_count = info->try_block_count;
  if (try_block_count > 16) {
    try_block_count = 16;
  }
  const uint32_t try_block_map_ptr = info->try_block_map_ptr;
  for (int32_t i = 0; i < try_block_count; ++i) {
    const uint32_t try_ptr =
        try_block_map_ptr + uint32_t(i) * uint32_t(sizeof(x_TryBlockMapEntry));
    if (!IsGuestRangeReadable(try_ptr, sizeof(x_TryBlockMapEntry))) {
      break;
    }
    auto* try_block =
        kernel_memory()->TranslateVirtual<x_TryBlockMapEntry*>(try_ptr);
    if (state < int32_t(try_block->try_low) ||
        state > int32_t(try_block->try_high)) {
      continue;
    }
    int32_t catch_count = try_block->catch_count;
    if (catch_count > 16) {
      catch_count = 16;
    }
    const uint32_t handler_array_ptr = try_block->handler_array_ptr;
    for (int32_t j = 0; j < catch_count; ++j) {
      const uint32_t handler_ptr =
          handler_array_ptr + uint32_t(j) * uint32_t(sizeof(x_HandlerType));
      if (!IsGuestRangeReadable(handler_ptr, sizeof(x_HandlerType))) {
        break;
      }
      auto* handler =
          kernel_memory()->TranslateVirtual<x_HandlerType*>(handler_ptr);
      if (!uint32_t(handler->type_ptr)) {
        *out_handler = handler->handler_address;
        return true;
      }
    }
    *out_reason =
        fmt::format("try block {} at state {} has no catch(...)", i, state);
    return false;
  }
  *out_reason = fmt::format("no try block covers state {}", state);
  return false;
}

struct CppDispatchPlan {
  std::vector<GuestFrame> frames;
  size_t catcher = 0;
  uint32_t funclet = 0;
};

// Decides whether a guest C++ throw can reach a catch(...) in an ancestor.
// Only when the unwind needs no guest code of its own, so every frame in
// between must be handler free with a prolog we can undo. Pure analysis, which
// lets the plan be logged before anything acts on it.
static bool PlanCppDispatch(PPCContext* context, CppDispatchPlan* plan,
                            std::string* log, std::string* out_reason) {
  const bool walked = WalkGuestFrames(context, &plan->frames);
  auto& frames = plan->frames;
  size_t catcher = 0;
  while (catcher < frames.size() && !(frames[catcher].packed >> 31)) {
    if (!frames[catcher].function) {
      *out_reason = fmt::format("frame #{} pc=0x{:08X} has no pdata entry",
                                catcher, frames[catcher].pc);
      return false;
    }
    ++catcher;
  }
  if (catcher >= frames.size()) {
    *out_reason =
        fmt::format("no frame with a handler in {} frames{}", frames.size(),
                    walked ? "" : ", stack walk incomplete");
    return false;
  }
  plan->catcher = catcher;
  const GuestFrame& frame = frames[catcher];
  if (!IsGuestRangeReadable(frame.function - 8, 8)) {
    *out_reason = "the handler words are unreadable";
    return false;
  }
  if (!FindGuestCatchAll(ReadGuestWord(frame.function - 4), frame.pc,
                         &plan->funclet, out_reason)) {
    return false;
  }
  if (!IsGuestRangeReadable(plan->funclet, 4)) {
    *out_reason = fmt::format("funclet 0x{:08X} is not code", plan->funclet);
    return false;
  }
  for (size_t i = 0; i < catcher; ++i) {
    if (!UnwindGuestFrame(frames[i], nullptr)) {
      *out_reason =
          fmt::format("frame #{} fn=0x{:08X} has a prolog we cannot undo", i,
                      frames[i].function);
      return false;
    }
  }

  // What it takes to check the handoff, logged before the funclet runs. A
  // fault in there would otherwise take the whole message with it.
  log->append(fmt::format(
      "\n  dispatching to catch(...) 0x{:08X} for frame #{} fn=0x{:08X} "
      "sp=0x{:08X}",
      plan->funclet, catcher, frame.function, frame.sp));
  uint32_t funclet_start = 0;
  uint32_t funclet_packed = 0;
  if (LookupGuestRuntimeFunction(plan->funclet, &funclet_start,
                                 &funclet_packed)) {
    log->append(fmt::format(
        "\n  funclet fn=0x{:08X} pdata=0x{:08X} prolog={} length={} eh={}",
        funclet_start, funclet_packed, funclet_packed & 0xFF,
        (funclet_packed >> 8) & 0x3FFFFF, funclet_packed >> 31));
  }
  if (IsGuestRangeReadable(plan->funclet, 128)) {
    log->append("\n  funclet code:");
    for (uint32_t i = 0; i < 32; ++i) {
      if (!(i % 8)) {
        log->append(fmt::format("\n    {:08X}:", plan->funclet + i * 4));
      }
      log->append(fmt::format(" {:08X}", ReadGuestWord(plan->funclet + i * 4)));
    }
  }
  return true;
}

// Rebuilds the catching frame's registers, runs the funclet the way
// __CxxFrameHandler would, then points lr at the address it hands back so the
// import thunk lands there on the way out.
// That jump strands the host JIT frames between the throw and the catcher.
// Guest state lives in the context and the guest stack, so the only cost is
// host stack, a few frames per throw, never reclaimed for the thread's life.
static void ApplyCppDispatch(PPCContext* context, const CppDispatchPlan& plan) {
  auto* thread = XThread::GetCurrentThread();
  if (!thread) {
    XELOGE("Guest C++ exception dispatch: no current thread");
    return;
  }
  const GuestFrame& frame = plan.frames[plan.catcher];
  for (size_t i = 0; i < plan.catcher; ++i) {
    UnwindGuestFrame(plan.frames[i], context);
  }
  context->r[1] = frame.sp;
  // A catch funclet rebuilds the catching function's frame pointer from r12,
  // reusing the offset that function's own prolog used. So r12 has to hold the
  // establisher frame, the sp the catching function was entered on.
  context->r[12] = frame.entry_sp;
  // ExecuteRaw passes the sentinel as the return address argument but does not
  // put it in lr, and the funclet blrs to whatever lr holds.
  context->lr = 0xBCBCBCBC;

  std::string handover =
      fmt::format("r1=0x{:08X} r12=0x{:08X}", frame.sp, frame.entry_sp);
  for (uint32_t i = 13; i < 32; ++i) {
    handover.append(fmt::format(" r{}=0x{:08X}", i, uint32_t(context->r[i])));
  }
  // On record before the funclet runs, a fault in there loses anything later.
  XELOGD("Guest C++ exception dispatch: entering 0x{:08X} with {}",
         plan.funclet, handover);

  if (!kernel_state()->processor()->ExecuteRaw(thread->thread_state(),
                                               plan.funclet)) {
    XELOGE("Guest C++ exception dispatch: the funclet did not resolve");
    return;
  }
  const uint32_t continuation = static_cast<uint32_t>(context->r[3]);
  if (!IsGuestRangeReadable(continuation, 4)) {
    XELOGE(
        "Guest C++ exception dispatch: funclet returned 0x{:08X}, which is not "
        "readable code, so the resume point is unknown",
        continuation);
    return;
  }
  context->r[1] = frame.sp;
  context->lr = continuation;
  XELOGD("Guest C++ exception dispatch: resuming at 0x{:08X} with sp=0x{:08X}",
         continuation, frame.sp);
}

void HandleCppException(pointer_t<X_EXCEPTION_RECORD> record,
                        PPCContext* context) {
  // C++ exception.
  // https://blogs.msdn.com/b/oldnewthing/archive/2010/07/30/10044061.aspx
  // http://www.drdobbs.com/visual-c-exception-handling-instrumentat/184416600
  // http://www.openrce.org/articles/full_view/21

  assert_true(record->number_parameters == 3);
  assert_true(record->exception_information[0] == 0x19930520);

  const uint32_t thrown_ptr = record->exception_information[1];
  const uint32_t throw_info_ptr = record->exception_information[2];

  // One error line says a throw happened and what became of it. Everything
  // that explains it is detail, and a delivered throw is routine.
  std::string thrown_type_name;
  std::string message = fmt::format("\n  object=0x{:08X} throw_info=0x{:08X}",
                                    thrown_ptr, throw_info_ptr);

  // Vftable for a throw by value, the thrown pointer itself for a throw by
  // pointer, which the leading .PA of the mangled type name marks.
  if (IsGuestRangeReadable(thrown_ptr, 4)) {
    message.append(fmt::format(
        "\n  object[0]=0x{:08X}",
        uint32_t(*kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(
            thrown_ptr))));
  }

  if (IsGuestRangeReadable(throw_info_ptr, sizeof(x_s__ThrowInfo))) {
    auto* throw_info =
        kernel_memory()->TranslateVirtual<x_s__ThrowInfo*>(throw_info_ptr);
    message.append(fmt::format("\n  attributes=0x{:08X}",
                               uint32_t(throw_info->attributes)));

    // First entry is the most derived type, the rest are its bases.
    const uint32_t array_ptr = throw_info->catchable_type_array_ptr;
    if (IsGuestRangeReadable(array_ptr, sizeof(uint32_t))) {
      auto* catchable_types =
          kernel_memory()->TranslateVirtual<x_s__CatchableTypeArray*>(
              array_ptr);
      int32_t count = catchable_types->number_catchable_types;
      if (count > 32) {
        count = 32;
      }
      for (int32_t i = 0; i < count; ++i) {
        const uint32_t entry_ptr = array_ptr + 4 + i * 4;
        if (!IsGuestRangeReadable(entry_ptr, sizeof(uint32_t))) {
          break;
        }
        const uint32_t catchable_ptr =
            *kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(entry_ptr);
        if (!IsGuestRangeReadable(catchable_ptr, sizeof(x_s__CatchableType))) {
          continue;
        }
        auto* catchable =
            kernel_memory()->TranslateVirtual<x_s__CatchableType*>(
                catchable_ptr);
        const uint32_t descriptor_ptr = catchable->type_ptr;
        auto name = ReadGuestTypeName(descriptor_ptr);
        if (!i) {
          thrown_type_name = name;
        }
        message.append(fmt::format(
            "\n  {}: {}", i == 0 ? "thrown type" : "  base type", name));
      }
    }
  }

  // Anything deriving from std::exception keeps the what() string right after
  // the vftable, so it is worth a look even though the layout is a guess. Only
  // for a throw by value, a leading .PA means the object is a pointer and the
  // word after it belongs to the caller.
  if (!thrown_type_name.starts_with(".PA") &&
      IsGuestRangeReadable(thrown_ptr + 4, 4)) {
    const uint32_t what_ptr =
        *kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(thrown_ptr + 4);
    auto what = ReadGuestString(what_ptr, 256);
    if (!what.empty()) {
      message.append(fmt::format("\n  possible what(): \"{}\"", what));
    }
  }

  const uint32_t sp = static_cast<uint32_t>(context->r[1]);
  message.append("\nGuest backtrace at the throw:");
  message.append(GetGuestBacktrace(context));

  CppDispatchPlan plan;
  std::string reason;
  const bool dispatch = PlanCppDispatch(context, &plan, &message, &reason);
  if (!dispatch) {
    message.append("\nGuest stack at the throw:");
    message.append(GetGuestStackDump(sp, 192));
    message.append("\nPointed-to memory:");
    message.append(GetGuestPointerDump(sp, 192));
  }

  const auto type = thrown_type_name.empty() ? "of an unknown type"
                                             : thrown_type_name.c_str();
  if (dispatch) {
    XELOGE(
        "Guest threw a C++ exception {}, delivering it to the catch(...) at "
        "0x{:08X}",
        type, plan.funclet);
  } else {
    XELOGE(
        "Guest threw a C++ exception {} that cannot be delivered, {}. The "
        "guest will run on into the throw.",
        type, reason);
  }

  // xe::debugging::Break();
  // Flushed before any guest code runs, the funclet can fault.
  XELOGD("Guest C++ exception detail:{}", message);

  if (dispatch) {
    ApplyCppDispatch(context, plan);
  }
}

// First phase of the 1888 kernel's exception dispatch (0x8006F838) on the
// running thread's registers; see util/seh_dispatch_exception.h. The kernel
// walks from its own wrapper frame; here the walk starts at the caller of
// RtlRaiseException with Iar = lr (the return address, where the kernel
// resumes). Returns true when a handler took the exception: the registers are
// then the (possibly handler-modified) CONTEXT and lr points at its Iar.
static bool TryDispatchGuestException(uint32_t er_ptr, PPCContext* context) {
  using namespace xe::kernel::util::seh;
  auto* thread = XThread::GetCurrentThread();
  if (!thread || !context || !IsGuestRangeReadable(er_ptr, 20)) {
    return false;
  }
  const uint32_t saved_lr = uint32_t(context->lr);
  const uint64_t saved_r1 = context->r[1];

  UnwindContext ctx{};
  for (uint32_t n = 0; n < 32; ++n) {
    ctx.gpr[n] = context->r[n];
    ctx.fpr[n] = std::bit_cast<uint64_t>(context->f[n]);
  }
  ctx.iar = saved_lr;
  ctx.lr = saved_lr;
  ctx.cr = uint32_t(context->cr());

  ExceptionRecord er;
  er.code = ReadGuestWord(er_ptr);
  er.flags = ReadGuestWord(er_ptr + 4);
  er.address = ReadGuestWord(er_ptr + 12);

  UnwindMemory mem;
  mem.read_insn = [](uint32_t pc) { return ReadGuestWord(pc); };
  mem.read32 = [](uint32_t a) { return ReadGuestWord(a); };
  mem.read64 = [](uint32_t a) { return LoadGuestQword(a); };
  mem.lookup_function = [](uint32_t pc, xe::kernel::util::PdataEntry* e) {
    FoundFunction f;
    if (!GuestFindFunction(pc, &f)) return false;
    *e = f.entry;
    return true;
  };

  const uint32_t scratch = kernel_memory()->SystemHeapAlloc(
      kGuestExceptionRecordSize + kGuestDispatcherContextSize +
      kGuestContextSize);
  if (!scratch) {
    return false;
  }
  const uint32_t er_addr = scratch;
  const uint32_t dc_addr = scratch + kGuestExceptionRecordSize;
  const uint32_t ctx_addr = dc_addr + kGuestDispatcherContextSize;

  DispatchExceptionEnv env;
  const uint32_t kpcr = uint32_t(context->r[13]);
  env.stack_high = ReadGuestWord(kpcr + 0x70);
  env.stack_low = ReadGuestWord(kpcr + 0x74);
  env.lookup = [](uint32_t pc, FoundFunction* out) {
    return GuestFindFunction(pc, out);
  };
  env.virtual_unwind = [&mem](uint32_t pc, const FoundFunction* found,
                              UnwindContext& c, uint32_t* next_pc,
                              bool* in_function, uint32_t* frame,
                              bool* wrote) {
    auto r = VirtualUnwind(pc, found ? &found->entry : nullptr, c, mem);
    if (r.status != VirtualUnwindStatus::kOk) {
      return false;
    }
    *next_pc = r.next_pc;
    *wrote = r.outputs_written;
    if (r.outputs_written) {
      *in_function = r.in_function;
      *frame = r.establisher_frame;
    }
    return true;
  };
  env.call_handler = [&](ExceptionRecord& e, uint32_t frame, UnwindContext& c,
                         DispatcherContext& dc) {
    // [Begin - 8] holds the handler; a bad one is treated as ContinueSearch.
    const uint32_t handler = ReadGuestWord(dc.entry.begin - 8);
    if (!IsGuestRangeReadable(handler, 4)) {
      XELOGE("Exception dispatch: handler 0x{:08X} of frame 0x{:08X} is not "
             "code",
             handler, frame);
      return int32_t(1);
    }
    std::memset(kernel_memory()->TranslateVirtual(er_addr), 0,
                kGuestExceptionRecordSize);
    StoreGuestWord(er_addr, e.code);
    StoreGuestWord(er_addr + 4, e.flags);
    StoreGuestWord(er_addr + 12, e.address);
    StoreGuestWord(dc_addr, dc.control_pc);
    StoreGuestWord(dc_addr + 4, dc.entry_address);
    StoreGuestWord(dc_addr + 8, dc.establisher_frame);
    StoreGuestWord(dc_addr + 12, ctx_addr);
    WriteGuestContext(ctx_addr, c);
    uint64_t args[4] = {er_addr, frame, ctx_addr, dc_addr};
    const uint64_t result = kernel_state()->processor()->Execute(
        thread->thread_state(), handler, args, 4);
    context->lr = saved_lr;
    context->r[1] = saved_r1;
    ReadGuestContext(ctx_addr, &c);
    e.flags = ReadGuestWord(er_addr + 4);
    dc.establisher_frame = ReadGuestWord(dc_addr + 8);
    return int32_t(result);
  };
  env.raise_status = [](uint32_t status) {
    XELOGE("Exception dispatch: the kernel would raise 0x{:08X} here; not "
           "delivered",
           status);
  };

  const auto result = DispatchException(er, ctx, env);
  kernel_memory()->SystemHeapFree(scratch);
  context->lr = saved_lr;
  context->r[1] = saved_r1;
  if (result != DispatchExceptionResult::kHandled) {
    return false;
  }
  for (uint32_t n = 0; n < 32; ++n) {
    context->r[n] = ctx.gpr[n];
    context->f[n] = std::bit_cast<double>(ctx.fpr[n]);
  }
  context->set_cr(ctx.cr);
  context->lr = ctx.iar;
  return true;
}

void RtlRaiseException_entry(pointer_t<X_EXCEPTION_RECORD> record,
                             const ppc_context_t& context) {
  switch (record->code) {
    case 0x406D1388: {
      HandleSetThreadName(record);
      return;
    }
    case 0xE06D7363: {
      HandleCppException(record, context);
      return;
    }
  }

  // Warnings and breakpoints (0x8xxxxxxx) went to the kernel debugger, not to
  // the frames' handlers; they are still only logged. Any other code gets the
  // first dispatch phase: a handler that continues execution resumes the guest
  // after the call. Without one it is logged as before.
  if ((uint32_t(record->code) >> 28) != 8 &&
      TryDispatchGuestException(record.guest_address(), context)) {
    XELOGD("Guest exception 0x{:08X} handled by a frame handler",
           uint32_t(record->code));
    return;
  }

  // RtlRaiseException definitely wasn't a noreturn function, we can return
  // safe-ish
  // Sem desenrolar: registra o código para medir quais jogos lançam exceções
  // que o emulador ainda não trata.
  XELOGE(
      "Guest raised exception 0x{:08X} (flags 0x{:X}, address 0x{:08X}, {} "
      "parameters) that is not delivered",
      uint32_t(record->code), uint32_t(record->exception_flags),
      uint32_t(record->exception_address), uint32_t(record->number_parameters));
}
DECLARE_XBOXKRNL_EXPORT1(RtlRaiseException, kDebug, kSketchy);

// RtlCaptureContext(CONTEXT* context). In the real kernel (build 1888,
// 0x80060880) it stores ContextFlags = 0x17 and traps; the kernel fills the
// whole CONTEXT, 0xA40 bytes (see util/context_capture.h for the layout, read
// from KeContextFromKframes). Here the registers are the caller's: the Iar and
// the Lr are the return address (the kernel's Iar is the blr of its own stub,
// which returns to the Lr), r1 and the other registers as they are. The xam
// 17559 caller (the buffer overrun report) hands it a global buffer, ignores the
// result and reads nothing of it. Not seen in the kernel: the msr (0 here) and
// the word at 0x228 (0, which the kernel ignores on restore), and the VSCR is 0.
// Vectors are written as the 16 bytes of each register reversed, which is how
// this emulator keeps them: not checked with a guest that stores a vector.
void RtlCaptureContext_entry(lpvoid_t context_ptr,
                             const ppc_context_t& context) {
  if (!context_ptr ||
      !kernel_memory()->IsGuestRangeCommitted(
          context_ptr.guest_address(), uint32_t(util::context_layout::kSize))) {
    return;
  }
  auto captured = std::make_unique<util::CapturedContext>();
  std::memset(captured.get(), 0, sizeof(*captured));
  captured->flags = util::context_layout::kCaptureFlags;
  captured->iar = static_cast<uint32_t>(context->lr);
  captured->lr = static_cast<uint32_t>(context->lr);
  captured->ctr = context->ctr;
  for (size_t i = 0; i < 32; ++i) {
    captured->r[i] = context->r[i];
    std::memcpy(&captured->fpr[i], &context->f[i], 8);
  }
  captured->cr = static_cast<uint32_t>(context->cr());
  captured->xer = context->xer();
  captured->fpscr = context->fpscr.value;
  for (size_t i = 0; i < 128; ++i) {
    for (size_t k = 0; k < 16; ++k) {
      captured->vr[i][k] = context->v[i].u8[15 - k];
    }
  }
  util::WriteCapturedContext(context_ptr.as<uint8_t*>(), *captured);
}
DECLARE_XBOXKRNL_EXPORT1(RtlCaptureContext, kDebug, kSketchy);

void KeBugCheckEx_entry(dword_t code, dword_t param1, dword_t param2,
                        dword_t param3, dword_t param4) {
  auto msg =
      fmt::format("*** STOP: 0x{:08X} (0x{:08X}, 0x{:08X}, 0x{:08X}, 0x{:08X})",
                  static_cast<uint32_t>(code), static_cast<uint32_t>(param1),
                  static_cast<uint32_t>(param2), static_cast<uint32_t>(param3),
                  static_cast<uint32_t>(param4));
  XELOGE("{}", msg);
  fflush(stdout);

  if (xe::debugging::IsDebuggerAttached()) {
    xe::debugging::Break();
  }

  // Show crash dialog and suspend the guest thread instead of killing the
  // host process.
  auto current_thread = kernel::XThread::GetCurrentThread();
  const auto* emulator = kernel_state()->emulator();
  auto* display_window = emulator->display_window();
  auto* imgui_drawer = emulator->imgui_drawer();
  if (display_window && imgui_drawer) {
    auto dlg_msg = fmt::format(
        "The guest kernel has crashed (KeBugCheck).\n\n{}\n\n"
        "The faulting thread has been suspended.",
        msg);
    display_window->app_context().CallInUIThreadSynchronous(
        [imgui_drawer, &dlg_msg]() {
          xe::ui::ImGuiDialog::ShowMessageBox(imgui_drawer,
                                              "Guest Kernel Crash", dlg_msg);
        });
  }

  if (current_thread) {
    current_thread->Suspend(nullptr);
  }
}
DECLARE_XBOXKRNL_EXPORT2(KeBugCheckEx, kDebug, kStub, kImportant);

void KeBugCheck_entry(dword_t code) { KeBugCheckEx_entry(code, 0, 0, 0, 0); }
DECLARE_XBOXKRNL_EXPORT2(KeBugCheck, kDebug, kImplemented, kImportant);

}  // namespace xboxkrnl
}  // namespace kernel
}  // namespace xe

DECLARE_XBOXKRNL_EMPTY_REGISTER_EXPORTS(Debug);
