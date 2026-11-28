/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/kinect_stream_parser.h"

namespace {

using namespace xe::kernel::util;

constexpr size_t kFrame = 24;

// One 'RB' packet: header plus payload, the type little-endian at +2 and the
// size big-endian at +6 unless given.
std::vector<uint8_t> Packet(uint16_t type, std::vector<uint8_t> payload,
                            uint8_t sequence = 0, int size = -1) {
  const uint16_t s =
      uint16_t(size < 0 ? payload.size() + kKinectPacketHeaderBytes : size);
  std::vector<uint8_t> p = {'R',
                            'B',
                            uint8_t(type),
                            uint8_t(type >> 8),
                            0x5A,
                            sequence,
                            uint8_t(s >> 8),
                            uint8_t(s),
                            1,
                            2,
                            3,
                            4};
  p.insert(p.end(), payload.begin(), payload.end());
  return p;
}

std::vector<uint8_t> Bytes(uint8_t first, size_t count) {
  std::vector<uint8_t> b(count);
  for (size_t i = 0; i < count; ++i) {
    b[i] = uint8_t(first + i);
  }
  return b;
}

struct Harness {
  KinectStreamParser parser{kFrame};
  std::vector<std::vector<uint8_t>> frames;
  void Feed(const std::vector<uint8_t>& iso) {
    parser.Feed(iso.data(), iso.size(),
                [this](std::vector<uint8_t>& f) { frames.push_back(f); });
  }
  // A whole frame: start, middle and end with 8 bytes each.
  void Frame(uint8_t first, uint16_t base = 0x7100) {
    Feed(Packet(base, Bytes(first, 8)));
    Feed(Packet(base + 0x100, Bytes(first + 8, 8)));
    Feed(Packet(base + 0x400, Bytes(first + 16, 8)));
  }
};

TEST_CASE("Kinect stream: frame from start, middle and end", "[kinectstream]") {
  Harness h;
  h.Frame(0);
  REQUIRE(h.frames.size() == 1);
  REQUIRE(h.frames[0] == Bytes(0, kFrame));
  h.Frame(100, 0x8100);
  REQUIRE(h.frames.size() == 2);
  REQUIRE(h.frames[1] == Bytes(100, kFrame));
  REQUIRE(h.parser.counters().frames == 2);
  REQUIRE(h.parser.counters().starts == 2);
  REQUIRE(h.parser.counters().middles == 2);
  REQUIRE(h.parser.counters().ends == 2);
}

TEST_CASE("Kinect stream: the camera's own bytes", "[kinectstream]") {
  // A depth start as it comes off the wire: 'R' 'B' 00 71, size 20.
  std::vector<uint8_t> start = {'R', 'B', 0x00, 0x71, 0, 0, 0x00, 20,
                                0,   0,   0,    0};
  auto payload = Bytes(0, 8);
  start.insert(start.end(), payload.begin(), payload.end());
  Harness h;
  h.Feed(start);
  REQUIRE(h.parser.counters().starts == 1);
  REQUIRE(h.parser.counters().unknown_types == 0);
  // The bytes 71 00 are not a start.
  start[2] = 0x71;
  start[3] = 0x00;
  Harness w;
  w.Feed(start);
  REQUIRE(w.parser.counters().starts == 0);
  REQUIRE(w.parser.counters().unknown_types == 1);
}

TEST_CASE("Kinect stream: a header at an odd address is dropped",
          "[kinectstream]") {
  // One odd byte of payload leaves the next header odd; with 13 bytes of
  // payload in the ISO packet the parser drops that header's 12 bytes.
  Harness h;
  auto iso = Packet(0x7100, Bytes(0, 1));
  auto middle = Packet(0x7200, Bytes(1, 8));
  iso.insert(iso.end(), middle.begin(), middle.end());
  h.Feed(iso);
  REQUIRE(h.parser.counters().starts == 1);
  REQUIRE(h.parser.counters().middles == 0);
  REQUIRE(h.parser.counters().bad_headers == 0);
}

TEST_CASE("Kinect stream: Reset forgets the frame being built",
          "[kinectstream]") {
  Harness h;
  auto start = Packet(0x7100, Bytes(0, 16));
  h.Feed(std::vector<uint8_t>(start.begin(), start.begin() + 16));
  h.parser.Reset();
  h.Frame(40);
  REQUIRE(h.frames.size() == 1);
  REQUIRE(h.frames[0] == Bytes(40, kFrame));
  REQUIRE(h.parser.counters().restarts == 0);
}

TEST_CASE("Kinect stream: the sequence byte is not read", "[kinectstream]") {
  Harness h;
  h.Feed(Packet(0x7100, Bytes(0, 8), 7));
  h.Feed(Packet(0x7200, Bytes(8, 8), 200));
  h.Feed(Packet(0x7500, Bytes(16, 8), 3));
  REQUIRE(h.frames.size() == 1);
}

TEST_CASE("Kinect stream: only the payload the size at +6 gives",
          "[kinectstream]") {
  Harness h;
  // Fewer than 12 trailing bytes are dropped as a partial header.
  auto start = Packet(0x7100, Bytes(0, 8));
  start.insert(start.end(), {0xEE, 0xEE, 0xEE, 0xEE});
  h.Feed(start);
  h.Feed(Packet(0x7200, Bytes(8, 8)));
  h.Feed(Packet(0x7500, Bytes(16, 8)));
  REQUIRE(h.frames.size() == 1);
  REQUIRE(h.frames[0] == Bytes(0, kFrame));
  REQUIRE(h.parser.counters().bad_headers == 0);

  // 12 or more junk bytes are a bad header: the frame waits for a new start.
  Harness j;
  auto middle = Packet(0x7200, Bytes(8, 8));
  middle.insert(middle.end(), 12, 0xEE);
  j.Feed(Packet(0x7100, Bytes(0, 8)));
  j.Feed(middle);
  j.Feed(Packet(0x7500, Bytes(16, 8)));
  REQUIRE(j.frames.empty());
  REQUIRE(j.parser.counters().bad_headers == 1);
  j.Frame(50);
  REQUIRE(j.frames.size() == 1);
  REQUIRE(j.frames[0] == Bytes(50, kFrame));
  REQUIRE(j.parser.counters().restarts == 1);
}

TEST_CASE("Kinect stream: payload carried into the next packet",
          "[kinectstream]") {
  Harness h;
  auto start = Packet(0x7100, Bytes(0, 16));
  h.Feed(std::vector<uint8_t>(start.begin(), start.begin() + 20));
  h.Feed(std::vector<uint8_t>(start.begin() + 20, start.end()));
  h.Feed(Packet(0x7500, Bytes(16, 8)));
  REQUIRE(h.frames.size() == 1);
  REQUIRE(h.frames[0] == Bytes(0, kFrame));
}

TEST_CASE("Kinect stream: specials keep the frame", "[kinectstream]") {
  Harness h;
  h.Feed(Packet(0x7100, Bytes(0, 8)));
  h.Feed(Packet(0xF31F, Bytes(200, 8)));
  h.Feed(Packet(0x7200, Bytes(8, 8)));
  h.Feed(Packet(0xDEAD, {}));
  h.Feed(Packet(0x7500, Bytes(16, 8)));
  REQUIRE(h.frames.size() == 1);
  REQUIRE(h.frames[0] == Bytes(0, kFrame));
  REQUIRE(h.parser.counters().specials == 2);
  REQUIRE(h.parser.counters().last_special == 0xDEAD);
}

TEST_CASE("Kinect stream: unknown type and bad size", "[kinectstream]") {
  Harness h;
  h.Feed(Packet(0x7100, Bytes(0, 8)));
  h.Feed(Packet(0x7300, Bytes(8, 8)));
  h.Feed(Packet(0x7200, Bytes(8, 8)));
  h.Feed(Packet(0x7500, Bytes(16, 8)));
  REQUIRE(h.frames.empty());
  REQUIRE(h.parser.counters().unknown_types == 1);

  Harness s;
  s.Feed(Packet(0x7100, Bytes(0, 8)));
  s.Feed(Packet(0x7200, Bytes(8, 8), 0, 11));
  s.Feed(Packet(0x7200, Bytes(8, 8), 0, 2048));
  REQUIRE(s.parser.counters().bad_headers == 2);
  // 2047 is still a good size.
  KinectStreamParser big(4096);
  auto p = Packet(0x7100, Bytes(0, 2035));
  REQUIRE(p.size() == 2047);
  big.Feed(p.data(), p.size(), [](std::vector<uint8_t>&) {});
  REQUIRE(big.counters().bad_headers == 0);
  REQUIRE(big.counters().starts == 1);
}

TEST_CASE("Kinect stream: a start mid-frame restarts it", "[kinectstream]") {
  Harness h;
  h.Feed(Packet(0x7100, Bytes(0, 8)));
  h.Feed(Packet(0x7200, Bytes(8, 8)));
  h.Frame(60);
  REQUIRE(h.frames.size() == 1);
  REQUIRE(h.frames[0] == Bytes(60, kFrame));
  REQUIRE(h.parser.counters().restarts == 1);
}

TEST_CASE("Kinect stream: short and long frames", "[kinectstream]") {
  // An end short of the buffer keeps it; the next start restarts it.
  Harness s;
  s.Feed(Packet(0x7100, Bytes(0, 8)));
  s.Feed(Packet(0x7500, Bytes(8, 8)));
  REQUIRE(s.frames.empty());
  s.Frame(70);
  REQUIRE(s.frames.size() == 1);
  REQUIRE(s.parser.counters().restarts == 1);

  // Bytes past the buffer in the end packet: counted, the frame still goes.
  Harness l;
  l.Feed(Packet(0x7100, Bytes(0, 8)));
  l.Feed(Packet(0x7200, Bytes(8, 8)));
  l.Feed(Packet(0x7500, Bytes(16, 12)));
  REQUIRE(l.frames.size() == 1);
  REQUIRE(l.frames[0] == Bytes(0, kFrame));
  REQUIRE(l.parser.counters().overflows == 1);

  // Filled before the end: never delivered, and pending for the next start.
  Harness m;
  m.Feed(Packet(0x7100, Bytes(0, 16)));
  m.Feed(Packet(0x7200, Bytes(16, 12)));
  m.Feed(Packet(0x7500, Bytes(28, 8)));
  REQUIRE(m.frames.empty());
  // The end's payload has nowhere to go either: a second overflow.
  REQUIRE(m.parser.counters().overflows == 2);
  m.Frame(80);
  REQUIRE(m.frames.size() == 1);
  REQUIRE(m.parser.counters().restarts == 1);
}

TEST_CASE("Kinect stream: middles and ends before a start are dropped",
          "[kinectstream]") {
  Harness h;
  h.Feed(Packet(0x7200, Bytes(8, 8)));
  h.Feed(Packet(0x7500, Bytes(16, 8)));
  REQUIRE(h.frames.empty());
  h.Frame(0);
  REQUIRE(h.frames.size() == 1);
  REQUIRE(h.parser.counters().restarts == 0);
}

TEST_CASE("Kinect stream: 16 bad packets in a row are tolerated",
          "[kinectstream]") {
  KinectIsoPacketErrors e;
  for (int i = 0; i < 16; ++i) {
    REQUIRE(e.OnPacket(false, false) == KinectIsoPacketAction::kSkip);
  }
  REQUIRE(e.OnPacket(false, false) == KinectIsoPacketAction::kRetireTransfer);
  // The count starts over, a cancelled packet does not count and a good one
  // resets it.
  for (int i = 0; i < 16; ++i) {
    REQUIRE(e.OnPacket(false, false) == KinectIsoPacketAction::kSkip);
  }
  REQUIRE(e.OnPacket(false, true) == KinectIsoPacketAction::kSkip);
  REQUIRE(e.OnPacket(true, false) == KinectIsoPacketAction::kParse);
  for (int i = 0; i < 16; ++i) {
    REQUIRE(e.OnPacket(false, false) == KinectIsoPacketAction::kSkip);
  }
  REQUIRE(e.OnPacket(false, false) == KinectIsoPacketAction::kRetireTransfer);
}

}  // namespace
