#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/common/point.hpp>

using runevision::common::Point;

TEST_CASE("Point provides arithmetic and normalized quarter rotations") {
    REQUIRE(Point::rotate({2, 3}, -1) == Point{3, -2});
    REQUIRE(Point{2, -3} + Point{-1, 4} == Point{1, 1});
    REQUIRE(Point{3, 4}.squaredMagnitude() == 25);
    const Point point{1, 2};
    REQUIRE_THROWS_AS(point.at(2), std::out_of_range);
}
