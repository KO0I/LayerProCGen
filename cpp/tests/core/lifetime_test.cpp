#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/core/abstract_data_layer.hpp>
#include <layerprocgen/core/layer_chunk.hpp>
#include <layerprocgen/core/layer_reference.hpp>

using namespace runevision::common;
using namespace runevision::layerprocgen;

namespace {
class FakeLayer final : public AbstractDataLayer {
public:
    void updateBounds() override {}
    bool isReady(const GridBounds&, int) const override { return true; }
    void shutdown() noexcept override { stopped = true; }
    bool stopped{};
};
class FakeChunk final : public LayerChunk {
public:
    void create(int, bool) override {}
};
}

TEST_CASE("LayerRegistry owns layers and shuts them down before release") {
    LayerRegistry registry;
    auto layer = std::make_shared<FakeLayer>();
    std::weak_ptr<FakeLayer> weak = layer;
    registry.add("fake", layer);
    layer.reset();
    REQUIRE_FALSE(weak.expired());
    registry.shutdown();
    REQUIRE(weak.expired());
}

TEST_CASE("LayerReference is cycle-free and reports expiration") {
    LayerReference<FakeLayer> reference;
    {
        auto layer = std::make_shared<FakeLayer>();
        reference = layer;
        REQUIRE(reference.lock() == layer);
    }
    REQUIRE_FALSE(reference.lock());
}

TEST_CASE("LayerChunk incarnation changes whenever pooled identity is reset") {
    FakeChunk chunk;
    const auto original = chunk.incarnation();
    chunk.resetIncarnation({3, 4});
    REQUIRE(chunk.index() == Point{3, 4});
    REQUIRE(chunk.incarnation() != original);
    REQUIRE(chunk.isCurrent(chunk.incarnation()));
    REQUIRE_FALSE(chunk.isCurrent(original));
}
