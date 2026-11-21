/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_CPU_XEX_IMAGE_LAYOUT_H_
#define XENIA_CPU_XEX_IMAGE_LAYOUT_H_

#include <cstdint>

namespace xe {
namespace cpu {

// Sizes the loader of a basic compressed XEX image takes from the file's
// headers: how many compression blocks there are, and how big the image is.
// The block count was (info_size - 8) / 8 in 32 bits, so an info size under 8
// gave about 0x1FFFFFFF blocks, read from far past the header; and the total
// of the pages was summed in 32 bits, so a big enough page count wrapped to a
// small image that the blocks were then written past.

// The number of basic compression blocks. |info_size| is the field of the
// file format info, which counts its own 8 bytes before the blocks, and
// |available| the bytes of the XEX header from where the file format info
// starts.
inline bool BasicCompressionBlockCount(uint32_t info_size, uint64_t available,
                                       uint32_t* block_count) {
  if (info_size < 8 || info_size > available) {
    return false;
  }
  *block_count = (info_size - 8) / 8;
  return true;
}

// Whether |count| page descriptors, of 4 bytes, fit in |available| bytes.
inline bool PageDescriptorsFit(uint32_t count, uint64_t available) {
  return uint64_t(count) * 4 <= available;
}

// Adds a section's pages to the image size in |*total|. False when it passes
// what 32 bits hold, and |*total| is left alone.
inline bool AddPageBytes(uint32_t* total, uint32_t page_count,
                         uint32_t page_size) {
  const uint64_t sum = uint64_t(*total) + uint64_t(page_count) * page_size;
  if (sum > UINT32_MAX) {
    return false;
  }
  *total = static_cast<uint32_t>(sum);
  return true;
}

}  // namespace cpu
}  // namespace xe

#endif  // XENIA_CPU_XEX_IMAGE_LAYOUT_H_
