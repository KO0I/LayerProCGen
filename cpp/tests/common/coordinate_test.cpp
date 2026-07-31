#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/common/coordinate.hpp>

using namespace runevision::common;

TEST_CASE("floor and ceil division preserve C# negative-coordinate semantics") {
    REQUIRE(floor_div(9, 4) == 2);
    REQUIRE(floor_div(-9, 4) == -3);
    REQUIRE(ceil_div(9, 4) == 3);
    REQUIRE(ceil_div(-9, 4) == -2);
    REQUIRE(positive_mod(-9, 4) == 3);
    REQUIRE_THROWS_AS(floor_div(1, 0), std::invalid_argument);
}
