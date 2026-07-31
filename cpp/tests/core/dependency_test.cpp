#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <layerprocgen/core/dependency.hpp>

using namespace runevision::common;
using namespace runevision::layerprocgen;

TEST_CASE("LayerDependency expands consumer bounds and retains requested level") {
    LayerDependency dependency{{2, 3}, 4};
    const GridBounds consumer{{10, 20}, {30, 50}};
    REQUIRE(dependency.requiredBounds(consumer) == GridBounds{{8, 17}, {32, 53}});
    REQUIRE(dependency.level() == 4);
}

TEST_CASE("LayerDependency bound expansion preserves unchecked C# wrapping") {
    constexpr auto maximum = std::numeric_limits<std::int32_t>::max();
    constexpr auto minimum = std::numeric_limits<std::int32_t>::min();
    const LayerDependency dependency{{1, 1}, 0};
    REQUIRE(dependency.requiredBounds({{minimum, minimum}, {maximum, maximum}}) ==
            GridBounds{{maximum, maximum}, {minimum, minimum}});
}

TEST_CASE("TopLayerDependency converts centered world bounds to chunk bounds across zero") {
    TopLayerDependency dependency{{5, 5}, {6, 6}, 2};
    REQUIRE(dependency.worldBounds() == GridBounds{{2, 2}, {8, 8}});
    REQUIRE(dependency.chunkBounds({4, 4}) == GridBounds{{0, 0}, {2, 2}});
    dependency.setFocus({-1, -1});
    REQUIRE(dependency.chunkBounds({4, 4}) == GridBounds{{-1, -1}, {1, 1}});
    REQUIRE_THROWS_AS(dependency.chunkBounds({0, 4}), std::invalid_argument);
}
