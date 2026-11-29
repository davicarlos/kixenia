/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <array>
#include <cstdint>
#include <cstring>

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/avatar_editing.h"

namespace {

using namespace xe::kernel::util::avatar_editing;
namespace manifest_rules = xe::kernel::util::avatar_manifest;

using Manifest = std::array<uint8_t, kManifestSize>;
using Id = std::array<uint8_t, 16>;

// An id like a stock part's: the full mask in the first word, and a tag.
Id MakeId(uint32_t mask, uint8_t tag) {
  Id id = {};
  StoreBe32(id.data(), mask);
  id[5] = tag;
  id[7] = 3;
  id[15] = 0xE0;
  return id;
}

bool WearId(Manifest& m, const Id& id, std::array<uint32_t, 3> colors = {}) {
  return Wear(m.data(), id.data(), LoadBe32(id.data()), colors);
}

// An avatar wearing hair, a top, a bottom and shoes, each also kept as the
// default of its category.
Manifest Dressed() {
  Manifest m = {};
  const uint32_t masks[] = {0x4, 0x8, 0x10, 0x20};
  for (uint8_t i = 0; i < 4; ++i) {
    REQUIRE(WearId(m, MakeId(masks[i], uint8_t(0x10 + i))));
  }
  return m;
}

}  // namespace

TEST_CASE("Avatar editing sorts parts by kind", "[avatar_editing]") {
  REQUIRE(KindOf(0x1) == Kind::kHead);
  REQUIRE(KindOf(0x2) == Kind::kBody);
  REQUIRE(KindOf(0) == Kind::kNone);
  REQUIRE(KindOf(0x1000000) == Kind::kNone);  // animations
  REQUIRE(KindOf(0x100000) == Kind::kChin);
  REQUIRE(KindOf(0x80000) == Kind::kNose);
  REQUIRE(KindOf(0x200000) == Kind::kEars);
  REQUIRE(KindOf(0x8000) == Kind::kMouth);
  REQUIRE(KindOf(0x2000) == Kind::kEyes);
  REQUIRE(KindOf(0x4000) == Kind::kEyebrows);
  REQUIRE(KindOf(0x10000) == Kind::kFacialHair);
  REQUIRE(KindOf(0x40000) == Kind::kEyeShadow);
  REQUIRE(KindOf(0x20000) == Kind::kFacialMarks);
  REQUIRE(KindOf(0x4) == Kind::kHair);
  REQUIRE(KindOf(0x8) == Kind::kTop);
  REQUIRE(KindOf(0x208) == Kind::kTop);  // a long sleeve over the wrist
  REQUIRE(KindOf(0x10) == Kind::kBottom);
  REQUIRE(KindOf(0x20) == Kind::kShoes);
  REQUIRE(KindOf(0x40) == Kind::kHeadwear);
  REQUIRE(KindOf(0x44) == Kind::kHeadwear);  // a hat with its own hair
  REQUIRE(KindOf(0x80) == Kind::kGloves);
  REQUIRE(KindOf(0xA80) == Kind::kGloves);
  REQUIRE(KindOf(0x100) == Kind::kGlasses);
  REQUIRE(KindOf(0x200) == Kind::kWristwear);
  REQUIRE(KindOf(0x400) == Kind::kEarrings);
  REQUIRE(KindOf(0x800) == Kind::kRing);
  REQUIRE(KindOf(0x1000) == Kind::kProp);
  REQUIRE(KindOf(0x18) == Kind::kCostume);
  REQUIRE(KindOf(0x800018) == Kind::kCostume);
  REQUIRE(KindOf(0x1008) == Kind::kNone);  // a prop can't be clothing

  REQUIRE(IsShape(Kind::kEars));
  REQUIRE(ShapeSlot(Kind::kNose) == 1);
  REQUIRE(IsFaceTexture(Kind::kFacialMarks));
  REQUIRE(FaceTextureSlot(Kind::kMouth) == 0);
  REQUIRE(FaceTextureSlot(Kind::kEyes) == kEyesSlot);
  REQUIRE(FaceTextureSlot(Kind::kEyeShadow) == kEyeShadowSlot);
  REQUIRE(IsWearable(Kind::kCostume));
  REQUIRE_FALSE(IsWearable(Kind::kFacialMarks));
}

TEST_CASE("Avatar editing steps height and weight", "[avatar_editing]") {
  Manifest m = {};
  REQUIRE(BodyScale(m.data(), kHeight) == 0.0f);
  SetBodyScale(m.data(), kHeight, 0.5f);
  SetBodyScale(m.data(), kWeight, -3.0f);
  REQUIRE(BodyScale(m.data(), kHeight) == 0.5f);
  REQUIRE(BodyScale(m.data(), kWeight) == -1.0f);
  // Big endian floats: the height at +8, the weight at +4.
  REQUIRE(m[8] == 0x3F);
  REQUIRE(m[9] == 0x00);
  REQUIRE(m[4] == 0xBF);
  REQUIRE(m[5] == 0x80);
  // Garbage reads as the average.
  m[8] = 0x7F;
  m[9] = 0xC0;
  REQUIRE(BodyScale(m.data(), kHeight) == 0.0f);

  REQUIRE(BodyStep(-1.0f) == 0);
  REQUIRE(BodyStep(0.0f) == 2);
  REQUIRE(BodyStep(0.3f) == 3);
  REQUIRE(BodyStep(1.0f) == 4);
}

TEST_CASE("Avatar editing keeps colours opaque", "[avatar_editing]") {
  Manifest m = {};
  SetColor(m.data(), kHairColor, 0x00123456);
  REQUIRE(GetColor(m.data(), kHairColor) == 0xFF123456);
  REQUIRE(m[kColors + 4] == 0xFF);
  REQUIRE(GetColor(m.data(), kSkinColor) == 0);
}

TEST_CASE("Avatar editing fills face slots", "[avatar_editing]") {
  Manifest m = {};
  const Id mouth = MakeId(0x8000, 7);
  // Something left in the record's tail goes with the old choice.
  m[kFaceTextures + 0x10] = 0x3F;
  SetFaceTexture(m.data(), 0, mouth.data());
  REQUIRE(SameId(FaceTextureId(m.data(), 0), mouth.data()));
  REQUIRE(m[kFaceTextures + 0x10] == 0);
  SetFaceTexture(m.data(), 0, nullptr);
  REQUIRE(manifest_rules::IsNullId(FaceTextureId(m.data(), 0)));

  const Id nose = MakeId(0x80000, 8);
  SetShape(m.data(), 1, nose.data());
  REQUIRE(SameId(ShapeId(m.data(), 1), nose.data()));
  REQUIRE(manifest_rules::IsNullId(ShapeId(m.data(), 0)));
  SetShape(m.data(), 1, nullptr);
  REQUIRE(manifest_rules::IsNullId(ShapeId(m.data(), 1)));
}

TEST_CASE("Avatar editing swaps eye shadow, keeping its record",
          "[avatar_editing]") {
  Manifest m = {};
  REQUIRE_FALSE(HasEyeShadow(m.data()));
  const Id shadow = MakeId(0x40000, 1);
  SetEyeShadow(m.data(), shadow.data());
  REQUIRE(HasEyeShadow(m.data()));
  uint8_t* tail = m.data() + kFaceTextures + kEyeShadowSlot * 0x20 + 0x10;
  tail[3] = 0x42;
  const Id other = MakeId(0x40000, 2);
  SetEyeShadow(m.data(), other.data());
  REQUIRE(SameId(FaceTextureId(m.data(), kEyeShadowSlot), other.data()));
  REQUIRE(tail[3] == 0x42);
  SetEyeShadow(m.data(), nullptr);
  REQUIRE_FALSE(HasEyeShadow(m.data()));
  REQUIRE(tail[3] == 0);
}

TEST_CASE("Avatar editing swaps worn parts", "[avatar_editing]") {
  Manifest m = Dressed();
  REQUIRE(manifest_rules::CountParts(m.data()) == 4);

  // A hat sits beside the rest.
  REQUIRE(WearId(m, MakeId(0x40, 1), {0xFF112233, 0xFF445566, 0xFF778899}));
  const int hat = WornPart(m.data(), Kind::kHeadwear);
  REQUIRE(hat == 4);
  REQUIRE(PartColors(m.data(), hat)[1] == 0xFF445566);
  SetPartColors(m.data(), hat, {1, 2, 3});
  REQUIRE(PartColors(m.data(), hat)[2] == 3);

  // An outfit replaces the top and the bottom; the record keeps the low
  // half of its mask, the id the whole of it.
  REQUIRE(WearId(m, MakeId(0x800018, 2)));
  const int outfit = WornPart(m.data(), Kind::kCostume);
  REQUIRE(outfit >= 0);
  REQUIRE(manifest_rules::Mask(PartRecord(m.data(), outfit)) == 0x18);
  REQUIRE(WornPart(m.data(), Kind::kTop) < 0);
  REQUIRE(PartCovering(m.data(), 0x10) == outfit);
  REQUIRE(manifest_rules::CountParts(m.data()) == 4);

  // A top on its own brings the default bottom back.
  REQUIRE(WearId(m, MakeId(0x8, 3)));
  const int bottom = WornPart(m.data(), Kind::kBottom);
  REQUIRE(bottom >= 0);
  REQUIRE(SameId(PartRecord(m.data(), bottom), MakeId(0x10, 0x12).data()));
}

TEST_CASE("Avatar editing takes off only optional parts",
          "[avatar_editing]") {
  Manifest m = Dressed();
  REQUIRE(IsRequired(Kind::kHair));
  REQUIRE(IsRequired(Kind::kCostume));
  REQUIRE_FALSE(IsRequired(Kind::kHeadwear));

  REQUIRE_FALSE(TakeOff(m.data(), Kind::kTop));
  REQUIRE(WornPart(m.data(), Kind::kTop) >= 0);
  REQUIRE_FALSE(TakeOff(m.data(), Kind::kGlasses));  // none worn

  REQUIRE(WearId(m, MakeId(0x100, 1)));
  REQUIRE(WearId(m, MakeId(0x400, 2)));
  REQUIRE(manifest_rules::CountParts(m.data()) == 6);
  REQUIRE(TakeOff(m.data(), Kind::kGlasses));
  REQUIRE(WornPart(m.data(), Kind::kGlasses) < 0);
  REQUIRE(manifest_rules::CountParts(m.data()) == 5);
  // The earrings moved up and stay worn.
  REQUIRE(WornPart(m.data(), Kind::kEarrings) == 4);
}

TEST_CASE("Avatar editing gives the hair back with the hat off",
          "[avatar_editing]") {
  Manifest m = Dressed();
  // A hat that comes with its own hair takes the hair's place.
  REQUIRE(WearId(m, MakeId(0x44, 1)));
  REQUIRE(WornPart(m.data(), Kind::kHair) < 0);
  REQUIRE(TakeOff(m.data(), Kind::kHeadwear));
  const int hair = WornPart(m.data(), Kind::kHair);
  REQUIRE(hair >= 0);
  REQUIRE(SameId(PartRecord(m.data(), hair), MakeId(0x4, 0x10).data()));
}

TEST_CASE("Avatar editing takes accessories off", "[avatar_editing]") {
  Manifest m = Dressed();
  REQUIRE(WearId(m, MakeId(0x44, 1)));
  REQUIRE(WearId(m, MakeId(0x1000, 2)));
  REQUIRE(WearId(m, MakeId(0xA80, 3)));
  TakeOffAccessories(m.data());
  REQUIRE(manifest_rules::CountParts(m.data()) == 4);
  REQUIRE(WornPart(m.data(), Kind::kHair) >= 0);
  REQUIRE(PartCovering(m.data(), 0x1FC0) < 0);
}

TEST_CASE("Avatar editing leaves a full manifest alone", "[avatar_editing]") {
  Manifest m = Dressed();
  // Thirteen records of their own components fill the manifest.
  for (uint32_t bit = 6; bit < 15; ++bit) {
    REQUIRE(Wear(m.data(), MakeId(1u << bit, uint8_t(bit)).data(), 1u << bit,
                 {}));
  }
  REQUIRE(manifest_rules::CountParts(m.data()) == 13);
  const Manifest before = m;
  REQUIRE_FALSE(Wear(m.data(), MakeId(0x8000, 0x70).data(), 0x8000, {}));
  REQUIRE(m == before);
  // Swapping a part still works.
  REQUIRE(WearId(m, MakeId(0x40, 0x71)));
  REQUIRE(manifest_rules::CountParts(m.data()) == 13);
}

TEST_CASE("Avatar editing strips whatever covers accessories",
          "[avatar_editing]") {
  Manifest m = Dressed();
  // A top with a long sleeve over the wrist goes too, and the default top
  // comes back in its place.
  REQUIRE(WearId(m, MakeId(0x208, 1)));
  REQUIRE(WearId(m, MakeId(0x100, 2)));
  TakeOffAccessories(m.data());
  REQUIRE(PartCovering(m.data(), kAccessoryComponents) < 0);
  const int top = WornPart(m.data(), Kind::kTop);
  REQUIRE(top >= 0);
  REQUIRE(SameId(PartRecord(m.data(), top), MakeId(0x8, 0x11).data()));

  // "No headwear" takes off an outfit that comes with a hat, and the
  // defaults dress the avatar again.
  REQUIRE(WearId(m, MakeId(0x48, 3)));
  REQUIRE(WornPart(m.data(), Kind::kCostume) >= 0);
  REQUIRE(TakeOff(m.data(), Kind::kHeadwear));
  REQUIRE(WornPart(m.data(), Kind::kCostume) < 0);
  REQUIRE(WornPart(m.data(), Kind::kTop) >= 0);
}

TEST_CASE("Avatar editing seeds missing defaults", "[avatar_editing]") {
  // Parts written straight into the records, as random avatars come.
  Manifest m = {};
  const uint32_t masks[] = {0x4, 0x8, 0x10, 0x20};
  for (uint8_t i = 0; i < 4; ++i) {
    const Id id = MakeId(masks[i], uint8_t(0x20 + i));
    std::memcpy(PartRecord(m.data(), i), id.data(), 16);
    PartRecord(m.data(), i)[0x11] = uint8_t(masks[i]);
  }
  REQUIRE(LacksDefault(m.data(), 0x10));
  SeedDefaults(m.data());
  REQUIRE_FALSE(LacksDefault(m.data(), 0x10));
  // An outfit then a top: the bottom comes back.
  REQUIRE(WearId(m, MakeId(0x18, 1)));
  REQUIRE(WearId(m, MakeId(0x8, 2)));
  const int bottom = WornPart(m.data(), Kind::kBottom);
  REQUIRE(bottom >= 0);
  REQUIRE(SameId(PartRecord(m.data(), bottom), MakeId(0x10, 0x22).data()));

  // A default set by hand.
  Manifest n = {};
  REQUIRE(LacksDefault(n.data(), 0x4));
  SetDefault(n.data(), MakeId(0x4, 9).data(), 0x4, {1, 2, 3});
  REQUIRE_FALSE(LacksDefault(n.data(), 0x4));
  REQUIRE_FALSE(LacksDefault(n.data(), 0x40));  // not a required category
}

TEST_CASE("Avatar editing wears an installed item for its body",
          "[avatar_editing]") {
  Manifest m = Dressed();
  // An award top for the second body only, from an installed item.
  Id award = MakeId(0x8, 0x40);
  award[6] = 1;
  award[7] = 2;
  REQUIRE(WearItem(m.data(), award.data(), 1) ==
          WearItemResult::kOtherBody);
  REQUIRE_FALSE(IsWearing(m.data(), award.data()));
  REQUIRE(WearItem(m.data(), award.data(), 2) == WearItemResult::kWorn);
  REQUIRE(IsWearing(m.data(), award.data()));
  // It took the place of the top, in its own colours.
  REQUIRE_FALSE(IsWearing(m.data(), MakeId(0x8, 0x11).data()));
  const int part = WornPart(m.data(), Kind::kTop);
  REQUIRE(part >= 0);
  REQUIRE(PartColors(m.data(), part) == std::array<uint32_t, 3>{0, 0, 0});

  // An id naming no wearable component isn't one to wear.
  Id odd = MakeId(0x3, 0x41);
  REQUIRE(WearItem(m.data(), odd.data(), 3) == WearItemResult::kInvalid);
  // An outfit award, and a hat that comes with one, are.
  Id outfit = MakeId(0x800018, 0x43);
  REQUIRE(WearItem(m.data(), outfit.data(), 3) == WearItemResult::kWorn);
  REQUIRE(IsWearing(m.data(), outfit.data()));
  Id outfit_hat = MakeId(0x800044, 0x44);
  REQUIRE(WearItem(m.data(), outfit_hat.data(), 3) == WearItemResult::kWorn);
}

TEST_CASE("Avatar editing takes off the parts it is told to",
          "[avatar_editing]") {
  Manifest m = Dressed();
  Id award = MakeId(0x8, 0x40);
  award[6] = 1;
  REQUIRE(WearItem(m.data(), award.data(), 3) == WearItemResult::kWorn);
  Id hat = MakeId(0x40, 0x42);
  REQUIRE(WearId(m, hat));

  // Worn as the top, it also became the top to come back: dropping it
  // leaves the top bare, and the hat on, until another default is set.
  REQUIRE(TakeOffParts(m.data(), [&](const uint8_t* id) {
    return SameId(id, award.data());
  }));
  REQUIRE_FALSE(IsWearing(m.data(), award.data()));
  REQUIRE(LacksDefault(m.data(), 0x8));
  REQUIRE(WornPart(m.data(), Kind::kTop) < 0);
  REQUIRE(IsWearing(m.data(), hat.data()));
  const Id top = MakeId(0x8, 0x11);
  SetDefault(m.data(), top.data(), 0x8, {});
  REQUIRE(RestoreRequired(m.data()));
  REQUIRE(IsWearing(m.data(), top.data()));
  // Nothing picked: nothing changes.
  const Manifest before = m;
  REQUIRE_FALSE(TakeOffParts(m.data(), [](const uint8_t*) { return false; }));
  REQUIRE(m == before);
}
