#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/common/random_hash.hpp>

using runevision::common::RandomHash;

TEST_CASE("RandomHash matches source-derived single-value vectors") {
    REQUIRE(RandomHash{0}.hash(0) == 0x08d6d969U);
    REQUIRE(RandomHash{1}.hash(1) == 0xea951e9aU);
    REQUIRE(RandomHash{1234}.hash(-9) == 0x409497f3U);
    REQUIRE(RandomHash{0xffffffffU}.hash(0xffffffffU) == 0x20e3fb57U);
}
