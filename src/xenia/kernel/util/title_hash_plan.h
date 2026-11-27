/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_TITLE_HASH_PLAN_H_
#define XENIA_KERNEL_UTIL_TITLE_HASH_PLAN_H_

#include <cstdint>
#include <vector>

namespace xe {
namespace kernel {
namespace util {

// What XexTitleHash (kernel 17559, 0x8007E610) hashes of one title module:
// the image's pages, in order, whose page descriptor has bit 0 set (code and
// read-only data), less up to three ranges the loader writes to.
struct TitleHashRange {
  uint32_t start = 0;
  uint32_t end = 0;
};

struct TitleHashModule {
  uint32_t load_address = 0;
  uint32_t image_size = 0;
  uint32_t image_flags = 0;
  // Each page descriptor's first word: page count << 4 | section flags.
  std::vector<uint32_t> page_descriptors;
  uint32_t export_table = 0;
  // The image's .rdata and .text sections (from its PE header).
  TitleHashRange rdata;
  TitleHashRange text;
  // The import records' addresses, in the header's order.
  std::vector<uint32_t> import_records;
};

constexpr uint32_t TitleHashPageSize(uint32_t image_flags) {
  return (image_flags & 0x10000000) ? 0x10000 : 0x1000;
}

// 0x8007E040: the records in .rdata (4 bytes each) and in .text (16 bytes
// each) widen one range each, as the kernel updates them; the export table's
// first 16 bytes are the third.
inline void TitleHashExclusions(const TitleHashModule& module,
                                TitleHashRange out[3]) {
  out[0] = out[1] = out[2] = {};
  for (uint32_t record : module.import_records) {
    if (module.rdata.start <= record && record < module.rdata.end) {
      TitleHashRange& r = out[0];
      if (!r.start || !r.end) {
        r.start = record;
        r.end = record + 4;
      } else if (r.start > record) {
        r.start = record;
      } else if (record + 4 > r.end) {
        r.end = record + 4;
      }
    } else if (module.text.start <= record && record < module.text.end) {
      TitleHashRange& r = out[1];
      if (!r.start || !r.end) {
        r.end = record + 16;
        r.start = record;
      } else if (r.start > record) {
        r.start = record;
      } else if (record + 16 > r.end) {
        r.end = record + 16;
      }
    }
  }
  if (module.export_table) {
    out[2] = {module.export_table, module.export_table + 16};
  }
}

// 0x8007DD80: the descriptor word covering |address|, 0 if none.
inline uint32_t TitleHashDescriptorFor(const TitleHashModule& module,
                                       uint32_t address) {
  const uint32_t page_size = TitleHashPageSize(module.image_flags);
  if (address < module.load_address ||
      address >= module.load_address + module.image_size) {
    return 0;
  }
  uint32_t cursor = module.load_address;
  for (uint32_t descriptor : module.page_descriptors) {
    const uint32_t next = cursor + (descriptor >> 4) * page_size;
    if (address >= cursor && address < next) {
      return descriptor;
    }
    cursor = next;
  }
  return 0;
}

// 0x8007E1A0: cuts |x| out of the page, keeping what lies before it in |p1|
// and after it in |p2|.
inline void TitleHashCut(const TitleHashRange& page, const TitleHashRange& x,
                         TitleHashRange& p1, TitleHashRange& p2) {
  if (page.start < x.start) {
    if (p1.end > x.start) {
      p1.end = x.start;
    }
  } else {
    p1 = {};
  }
  if (page.end > x.end) {
    if (p2.start < x.end) {
      p2.start = x.end;
    }
  } else {
    p2 = {};
  }
}

// 0x8007E200 and 0x8007E2C8: the ranges to feed the HMAC for one module.
inline std::vector<TitleHashRange> TitleHashModuleRanges(
    const TitleHashModule& module) {
  std::vector<TitleHashRange> out;
  TitleHashRange excluded[3];
  TitleHashExclusions(module, excluded);
  const uint32_t page_size = TitleHashPageSize(module.image_flags);
  const uint32_t end = module.load_address + module.image_size;
  for (uint32_t start = module.load_address; start < end;
       start += page_size) {
    const TitleHashRange page = {start, start + page_size};
    if (!(TitleHashDescriptorFor(module, start) & 1)) {
      continue;
    }
    TitleHashRange p1 = page;
    TitleHashRange p2 = page;
    for (int i = 0; i < 3; ++i) {
      const TitleHashRange& x = excluded[i];
      if (i == 2 && (!x.start || !x.end)) {
        continue;
      }
      if (page.start < x.end && page.end > x.start) {
        TitleHashCut(page, x, p1, p2);
      }
    }
    if (p1.start && p1.end) {
      out.push_back(p1);
    }
    if (p2.start && p2.end && p2.start != p1.start && p2.end != p1.end) {
      out.push_back(p2);
    }
  }
  return out;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_TITLE_HASH_PLAN_H_
