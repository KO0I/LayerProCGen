#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/core/object_pool.hpp>

namespace {
struct Pooled {
    int value{};
    int resets{};
    void reset() { value = 0; ++resets; }
};
}

using runevision::layerprocgen::ObjectPool;

TEST_CASE("ObjectPool resets and reuses returned objects") {
    ObjectPool<Pooled> pool;
    auto first = pool.acquire();
    first->value = 42;
    auto* address = first.get();
    pool.release(std::move(first));
    REQUIRE(pool.inactiveCount() == 1);
    auto second = pool.acquire();
    REQUIRE(second.get() == address);
    REQUIRE(second->value == 0);
    REQUIRE(second->resets == 1);
    REQUIRE(pool.totalCount() == 1);
    REQUIRE(pool.activeCount() == 1);
}

TEST_CASE("ObjectPool rejects null releases") {
    ObjectPool<Pooled> pool;
    std::unique_ptr<Pooled> empty;
    REQUIRE_THROWS_AS(pool.release(std::move(empty)), std::invalid_argument);
}
