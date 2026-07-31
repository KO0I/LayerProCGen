#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/version.hpp>

TEST_CASE("library reports a non-empty version") {
    REQUIRE_FALSE(runevision::layerprocgen::version().empty());
}
