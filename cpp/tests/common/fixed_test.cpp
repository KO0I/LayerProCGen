#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/common/fixed.hpp>

using runevision::common::Fixed8;

TEST_CASE("Fixed8 preserves C# floor semantics") {
    REQUIRE(Fixed8{-1.1}.floorToInt() == -2);
    REQUIRE(Fixed8{-1.1}.ceilToInt() == -1);
    REQUIRE(Fixed8{5} / 2 == Fixed8{2.5});
    REQUIRE(Fixed8::lerp(Fixed8{2}, Fixed8{10}, Fixed8{0.25}) == Fixed8{4});
}
