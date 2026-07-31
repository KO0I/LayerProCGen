#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <layerprocgen/common/point.hpp>

using runevision::common::Point;

TEST_CASE("Point provides arithmetic and normalized quarter rotations") {
    REQUIRE(Point::rotate({2, 3}, -1) == Point{3, -2});
    REQUIRE(Point{2, -3} + Point{-1, 4} == Point{1, 1});
    REQUIRE(Point{3, 4}.squaredMagnitude() == 25);
    const Point point{1, 2};
    REQUIRE_THROWS_AS(point.at(2), std::out_of_range);
}

TEST_CASE("Point arithmetic preserves unchecked C# wrapping without C++ overflow") {
    constexpr auto maximum = std::numeric_limits<std::int32_t>::max();
    constexpr auto minimum = std::numeric_limits<std::int32_t>::min();
    REQUIRE(Point{maximum, minimum} + Point{1, -1} == Point{minimum, maximum});
    REQUIRE(Point{minimum, maximum} - Point{1, -1} == Point{maximum, minimum});
    REQUIRE(Point{maximum, minimum} * 2 == Point{-2, 0});
    REQUIRE(Point::rotate({minimum, maximum}, 2) == Point{minimum, -maximum});
    REQUIRE_THROWS_AS((Point{minimum, 0} / -1), std::overflow_error);
}
