#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/common/bounds.hpp>

using namespace runevision::common;

TEST_CASE("GridBounds is half-open but preserves C# touching overlap") {
    const GridBounds bounds{{-3, -2}, {5, 4}};
    REQUIRE(bounds.contains(Point{-3, -2}));
    REQUIRE_FALSE(bounds.contains(Point{5, 4}));
    REQUIRE(bounds.divided({4, 4}) == GridBounds{{-1, -1}, {2, 1}});
    REQUIRE(bounds.overlaps(GridBounds{{5, 0}, {6, 1}}));
}
