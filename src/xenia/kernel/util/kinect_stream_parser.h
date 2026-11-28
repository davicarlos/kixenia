/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KINECT_STREAM_PARSER_H_
#define XENIA_KERNEL_UTIL_KINECT_STREAM_PARSER_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace xe {
namespace kernel {
namespace util {

// The camera's isochronous stream parser (kernel 17559, 0x8014F488, state at
// ctx+200+60*stream). Each 'RB' packet has a 12-byte header: magic at +0, the
// type at +2 (u16 LE: the console swaps the halfword, 0x8014F770, so a depth
// start is the bytes 00 71), a byte at +4 the parser only copies, and the
// packet size with the header at +6 (u16 BE, 12 to 2047). The sequence byte
// at +5 is never read.
constexpr size_t kKinectPacketHeaderBytes = 12;
constexpr uint16_t kKinectPacketMaxBytes = 2047;

// Types at +2: 0x71/0x81 start, 0x72/0x82 middle, 0x75/0x85 end, for depth and
// color alike; three specials drop their payload and leave the frame as is.
constexpr uint16_t kKinectPacketDepthStart = 0x7100;
constexpr uint16_t kKinectPacketDepthMiddle = 0x7200;
constexpr uint16_t kKinectPacketDepthEnd = 0x7500;
constexpr uint16_t kKinectPacketColorStart = 0x8100;
constexpr uint16_t kKinectPacketColorMiddle = 0x8200;
constexpr uint16_t kKinectPacketColorEnd = 0x8500;
constexpr uint16_t kKinectPacketSpecialDead = 0xDEAD;
constexpr uint16_t kKinectPacketSpecialF31F = 0xF31F;
constexpr uint16_t kKinectPacketSpecialFade = 0xFADE;

struct KinectStreamCounters {
  uint32_t frames = 0;     // Delivered (ctx+4904 depth, +4944 color).
  uint32_t starts = 0;     // Starts that got a buffer (+4916, +4956).
  uint32_t middles = 0;    // (+4920, +4960)
  uint32_t ends = 0;       // (+4924, +4964)
  uint32_t specials = 0;   // 0xDEAD, 0xF31F and 0xFADE (0x8014F218).
  uint16_t last_special = 0;
  uint32_t unknown_types = 0;  // Out of sync on the type (+4984).
  uint32_t bad_headers = 0;    // No 'RB' or a size out of range (uncounted).
  uint32_t overflows = 0;      // Payload past the buffer (+4988).
  uint32_t restarts = 0;  // A start with a frame still being built (+4996).
};

// Parses the bytes of one stream's isochronous packets into frames of
// frame_bytes, as the console does with a title buffer of that capacity (the
// depth stream also completes at 0x67200, Kixenia's depth frame size).
class KinectStreamParser {
 public:
  explicit KinectStreamParser(size_t frame_bytes) : frame_bytes_(frame_bytes) {
    buffer_.reserve(frame_bytes);
  }

  const KinectStreamCounters& counters() const { return counters_; }

  // A new session: no frame, header or payload carried over.
  void Reset() {
    buffer_.clear();
    has_buffer_ = false;
    out_of_sync_ = false;
    idle_ = true;
    end_seen_ = false;
    skip_ = 0;
    payload_left_ = 0;
  }
  // Frames are delivered as a vector the callee may swap out.
  std::vector<uint8_t>& buffer() { return buffer_; }

  // Feeds one isochronous packet. on_frame(std::vector<uint8_t>&) gets every
  // frame completed by it.
  template <typename OnFrame>
  void Feed(const uint8_t* data, size_t length, OnFrame&& on_frame) {
    size_t p = 0;
    // r25: the buffer in use for the rest of this packet. A buffer filled
    // without an end stays pending in has_buffer_ but takes no more bytes
    // here.
    bool buffer_live = has_buffer_;
    while (p < length) {
      const size_t remaining = length - p;
      if (out_of_sync_) {
        // 0x8014F56C: wait for a start and look for a header right here.
        idle_ = true;
        end_seen_ = false;
        payload_left_ = 0;
      } else if (payload_left_) {
        // 0x8014F5B4: payload of the current packet.
        size_t n = std::min(payload_left_, remaining);
        if (skip_) {
          n = std::min(n, skip_);
          skip_ -= n;
        } else if (buffer_live) {
          n = std::min(n, frame_bytes_ - buffer_.size());
          buffer_.insert(buffer_.end(), data + p, data + p + n);
        }
        p += n;
        payload_left_ -= n;
        if (!buffer_live || buffer_.size() < frame_bytes_) {
          continue;
        }
        // 0x8014F674: the buffer is full.
        if (!payload_left_) {
          if (end_seen_) {
            ++counters_.frames;
            has_buffer_ = false;
            on_frame(buffer_);
            buffer_.clear();
          }
          buffer_live = false;
          end_seen_ = false;
          idle_ = true;
        } else {
          ++counters_.overflows;
        }
        skip_ = payload_left_;
        continue;
      }
      // 0x8014F578: a header. It is parsed in place only when all 12 bytes
      // are in this packet at an even address; otherwise the bytes are copied
      // aside, but the count of copied bytes (state+24) is never advanced, so
      // they are dropped.
      const uint8_t* header = data + p;
      if (remaining < kKinectPacketHeaderBytes ||
          (reinterpret_cast<uintptr_t>(header) & 1)) {
        p += std::min(remaining, kKinectPacketHeaderBytes);
        continue;
      }
      p += kKinectPacketHeaderBytes;
      const uint16_t size = uint16_t(header[6] << 8 | header[7]);
      if (header[0] != 'R' || header[1] != 'B' ||
          uint16_t(size - kKinectPacketHeaderBytes) >
              kKinectPacketMaxBytes - kKinectPacketHeaderBytes) {
        // 0x8014F99C: out of sync; resume at the next 'R' after the header's
        // first byte past it, or try the next 12 bytes as a header.
        ++counters_.bad_headers;
        out_of_sync_ = true;
        const size_t left = length - p;
        if (left > 1) {
          const void* r = std::memchr(data + p + 1, 'R', left - 1);
          if (r) {
            p = static_cast<const uint8_t*>(r) - data;
            continue;
          }
        }
        skip_ = left;
        continue;
      }
      // 0x8014F750: a good header.
      out_of_sync_ = false;
      skip_ = 0;
      end_seen_ = false;
      payload_left_ = size - kKinectPacketHeaderBytes;
      const uint16_t type = uint16_t(header[3] << 8 | header[2]);
      switch (type) {
        case kKinectPacketDepthMiddle:
        case kKinectPacketColorMiddle:
          if (idle_) {
            skip_ = payload_left_;
          }
          ++counters_.middles;
          break;
        case kKinectPacketDepthStart:
        case kKinectPacketColorStart:
          // 0x8014F848: a start with the buffer still in use restarts it.
          if (buffer_live) {
            ++counters_.restarts;
          }
          buffer_live = true;
          has_buffer_ = true;
          buffer_.clear();
          idle_ = false;
          ++counters_.starts;
          break;
        case kKinectPacketDepthEnd:
        case kKinectPacketColorEnd:
          if (!idle_) {
            end_seen_ = true;
          }
          ++counters_.ends;
          break;
        case kKinectPacketSpecialDead:
        case kKinectPacketSpecialF31F:
        case kKinectPacketSpecialFade:
          ++counters_.specials;
          counters_.last_special = type;
          skip_ = payload_left_;
          break;
        default:
          ++counters_.unknown_types;
          out_of_sync_ = true;
          break;
      }
    }
  }

 private:
  const size_t frame_bytes_;
  KinectStreamCounters counters_;
  std::vector<uint8_t> buffer_;
  bool has_buffer_ = false;  // state+0
  bool out_of_sync_ = false;  // state+4
  bool idle_ = true;          // state+8: waiting for a start
  bool end_seen_ = false;     // state+12
  size_t skip_ = 0;           // state+16
  size_t payload_left_ = 0;   // state+20
};

// The per-packet status check of the isochronous completion (0x801523EC): a
// good or short packet resets the error count and is parsed if it has bytes,
// a cancelled one is skipped, and any other error counts. Past 16 errors in a
// row the transfer is not queued again and the count starts over.
enum class KinectIsoPacketAction { kParse, kSkip, kRetireTransfer };

class KinectIsoPacketErrors {
 public:
  KinectIsoPacketAction OnPacket(bool ok, bool cancelled) {
    if (ok) {
      errors_ = 0;
      return KinectIsoPacketAction::kParse;
    }
    if (cancelled) {
      return KinectIsoPacketAction::kSkip;
    }
    if (++errors_ > 16) {
      errors_ = 0;
      return KinectIsoPacketAction::kRetireTransfer;
    }
    return KinectIsoPacketAction::kSkip;
  }

 private:
  uint8_t errors_ = 0;  // ctx+6208 depth, +6209 color
};

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KINECT_STREAM_PARSER_H_
