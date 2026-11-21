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

// De-blocking a normally compressed image. The blocks are the file's: each one
// starts with 4 bytes for the size of the next and 20 for its hash, then
// chunks of a 16 bit size and that many bytes, ended by a size of 0. The
// loader hashed and copied by those sizes without comparing them to the input
// or to the buffer they are copied to.

// Bytes of a block's own header: the next block's size and hash.
constexpr uint32_t kCompressedBlockHeaderSize = 4 + 20;

// Whether the block of |block_size| bytes at |pos| is inside an input of
// |input_size| bytes, and has room for its header.
inline bool CompressedBlockFits(uint32_t block_size, uint64_t pos,
                                uint64_t input_size) {
  return block_size >= kCompressedBlockHeaderSize &&
         pos + block_size <= input_size;
}

// Whether the 16 bit size of a chunk, at |pos|, is inside the block that ends
// at |block_end|.
inline bool CompressedChunkSizeFits(uint64_t pos, uint64_t block_end) {
  return pos + 2 <= block_end;
}

// Whether a chunk of |chunk_size| bytes that starts at |data_pos| in the input
// is inside its block, and the |d_pos| it is copied to leaves room for it in
// the buffer of |d_capacity| bytes.
inline bool CompressedChunkFits(uint64_t data_pos, uint64_t block_end,
                                uint32_t chunk_size, uint64_t d_pos,
                                uint64_t d_capacity) {
  return data_pos + chunk_size <= block_end &&
         d_pos + chunk_size <= d_capacity;
}

// Applying an XEX patch (a title update). The entries of a patch, and the
// moves of its descriptor, are the file's: an address and length that were
// written to or read from the image without a look at its size.

// Bytes of a delta patch entry before its data: the old and new addresses and
// the two lengths.
constexpr uint32_t kDeltaPatchEntryHeaderSize = 12;

// Whether the delta patch entry at |pos| of a patch of |patch_len| bytes is
// inside it, and what it reads and writes is inside |dest_size| bytes. A
// |compressed_len| of 0 fills with zeros at |new_addr|, 1 moves from
// |old_addr| to |new_addr|, and more is a delta whose data follows the header
// and whose window is the old bytes (which can't be longer than the window).
inline bool DeltaPatchEntryFits(uint64_t pos, uint64_t patch_len,
                                uint32_t old_addr, uint32_t new_addr,
                                uint32_t uncompressed_len,
                                uint32_t compressed_len, uint64_t dest_size,
                                uint32_t window_size) {
  if (pos + kDeltaPatchEntryHeaderSize > patch_len) {
    return false;
  }
  if (uint64_t(new_addr) + uncompressed_len > dest_size) {
    return false;
  }
  if (compressed_len == 0) {
    return true;
  }
  if (uint64_t(old_addr) + uncompressed_len > dest_size) {
    return false;
  }
  if (compressed_len == 1) {
    return true;
  }
  return pos + kDeltaPatchEntryHeaderSize + compressed_len <= patch_len &&
         uncompressed_len <= window_size;
}

// Whether moving |size| bytes from |source_offset| to |target_offset| stays
// inside an image of |image_size| bytes.
inline bool ImageMoveFits(uint32_t source_offset, uint32_t target_offset,
                          uint32_t size, uint64_t image_size) {
  return uint64_t(source_offset) + size <= image_size &&
         uint64_t(target_offset) + size <= image_size;
}

}  // namespace cpu
}  // namespace xe

#endif  // XENIA_CPU_XEX_IMAGE_LAYOUT_H_
