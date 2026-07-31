#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/core/rolling_grid.hpp>

using namespace runevision::common;
using runevision::layerprocgen::RollingGrid;

TEST_CASE("RollingGrid addresses negative coordinates and replaces exact cells") {
    RollingGrid<int> grid{2, 2, 2};
    grid.set({-1, -1}, 7);
    grid.set({1, 1}, 9);
    REQUIRE(grid.get({-1, -1}) == 7);
    REQUIRE(grid.get({1, 1}) == 9);
    REQUIRE(grid.size() == 2);
    REQUIRE(grid.erase({-1, -1}));
    REQUIRE_FALSE(grid.get({-1, -1}).has_value());
}
