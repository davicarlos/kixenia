/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/base/title_order.h"

#include <algorithm>
#include <string>
#include <vector>

#include "third_party/catch/include/catch.hpp"

namespace xe::base::test {

TEST_CASE("TitleSortKey folds case, accents and punctuation",
          "[title_order]") {
  CHECK(TitleSortKey("Halo 3") == "halo 3");
  CHECK(TitleSortKey("Épico ÇÃO Ñandú") == "epico cao nandu");
  CHECK(TitleSortKey("Dance! It's your Stage") == "dance it s your stage");
  CHECK(TitleSortKey("  Spaced   Out  ") == "spaced out");
  CHECK(TitleSortKey("Pokémon — Œuvre ß") == "pokemon ouvre s");
  CHECK(TitleSortKey("Łódź Šťastný") == "lodz stastny");
  CHECK(TitleSortKey("007™ Legends") == "007 legends");
  CHECK(TitleSortKey("Just Dance® 2015") == "just dance 2015");
  // Non-Latin text is kept as it is.
  CHECK(TitleSortKey("ドラゴン") == "ドラゴン");
}

TEST_CASE("TitleSortKey skips a leading article", "[title_order]") {
  CHECK(TitleSortKey("The King of Fighters XIII") == "king of fighters xiii");
  CHECK(TitleSortKey("THE  Elder Scrolls") == "elder scrolls");
  CHECK(TitleSortKey("A Kingdom for Keflings") == "kingdom for keflings");
  CHECK(TitleSortKey("An Untitled Story") == "untitled story");
  // Only a whole first word followed by a space.
  CHECK(TitleSortKey("A-Train HX") == "a train hx");
  CHECK(TitleSortKey("Theatrhythm") == "theatrhythm");
  CHECK(TitleSortKey("Angry Birds") == "angry birds");
  CHECK(TitleSortKey("The") == "the");
  CHECK(TitleSortKey("Game of the Year") == "game of the year");
}

TEST_CASE("CompareTitles orders numbers by value", "[title_order]") {
  CHECK(TitleLess("Just Dance 4", "Just Dance 2014"));
  CHECK(TitleLess("Just Dance 2015", "Just Dance 2016"));
  CHECK(TitleLess("FIFA 9", "FIFA 19"));
  CHECK(TitleLess("Game 007", "Game 8"));
  CHECK(TitleLess("10 Frame Bowling", "50 cent Blood On The Sand"));
  CHECK_FALSE(TitleLess("Just Dance 2014", "Just Dance 4"));
}

TEST_CASE("CompareTitles is a strict weak ordering", "[title_order]") {
  CHECK(CompareTitles("Halo", "Halo") == 0);
  // Same filing place, different text: still ordered, both ways agree.
  CHECK(CompareTitles("halo", "Halo") != 0);
  CHECK(CompareTitles("halo", "Halo") == -CompareTitles("Halo", "halo"));
  CHECK(TitleLess("Halo", "Halo 2"));
  CHECK_FALSE(TitleLess("Halo 2", "Halo"));
}

TEST_CASE("Library titles sort the way they are filed", "[title_order]") {
  std::vector<std::string> titles = {
      "The King Of Fighters XIII",
      "Zumba Fitness",
      "007 Legends",
      "Ápice",
      "angry Birds Trilogy",
      "Just Dance 2015",
      "Just Dance 4",
      "The Elder Scrolls V Skyrim",
      "Kinect Adventures",
      "50 cent Blood On The Sand",
      "Dance Central",
      "Dance! It's your Stage",
  };
  std::sort(titles.begin(), titles.end(), TitleLess);
  const std::vector<std::string> expected = {
      "007 Legends",
      "50 cent Blood On The Sand",
      "angry Birds Trilogy",
      "Ápice",
      "Dance Central",
      "Dance! It's your Stage",
      "The Elder Scrolls V Skyrim",
      "Just Dance 4",
      "Just Dance 2015",
      "Kinect Adventures",
      "The King Of Fighters XIII",
      "Zumba Fitness",
  };
  CHECK(titles == expected);
}

}  // namespace xe::base::test
