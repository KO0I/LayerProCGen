#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/common/floating_origin.hpp>

using runevision::common::FloatingOrigin;
using runevision::common::Point3;

TEST_CASE("FloatingOrigin invokes active handlers in reverse registration order") {
    FloatingOrigin origin;
    int first{}; int second{};
    auto firstToken = origin.registerHandler([&](Point3, Point3) { first = ++second; });
    const auto secondToken = origin.registerHandler([&](Point3, Point3) { second = 1; });
    origin.set({4, 5, 6});
    REQUIRE(second == 2);
    REQUIRE(first == 2);
    firstToken.reset();
    origin.set({7, 8, 9});
    REQUIRE(origin.current() == Point3{7, 8, 9});
}
