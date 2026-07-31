#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <vector>
#include <layerprocgen/core/chunk_based_data_layer.hpp>

using namespace runevision::common;
using namespace runevision::layerprocgen;

namespace {
struct RecordingChunk final : LayerChunk {
    inline static std::vector<std::string>* events{};

    void create(int level, bool destroy) override {
        events->push_back(std::string(destroy ? "destroy " : "create ") + std::to_string(level) +
                          " @ " + std::to_string(index().x) + "," + std::to_string(index().y));
    }
    void reset() { events->push_back("reset"); }
};

class ReadinessLayer final : public AbstractDataLayer {
public:
    void updateBounds() override {}
    bool isReady(const GridBounds& bounds, int level) const override {
        calls.push_back({bounds, level});
        return ready;
    }
    void shutdown() noexcept override {}

    struct Call { GridBounds bounds; int level; };
    mutable std::vector<Call> calls;
    bool ready{};
};

using RecordingLayer = ChunkBasedDataLayer<RecordingChunk>;
}

TEST_CASE("ChunkBasedDataLayer floors negative world coordinates and upgrades in exact order") {
    std::vector<std::string> events;
    RecordingChunk::events = &events;
    RecordingLayer layer{{4, 4}, 3, 4, 4};

    REQUIRE(layer.worldToChunk({-1, -5}) == Point{-1, -2});
    layer.setRequiredBounds({{-4, -4}, {0, 0}}, 2);
    layer.updateBounds();

    REQUIRE(events == std::vector<std::string>{
        "create 0 @ -1,-1", "create 1 @ -1,-1", "create 2 @ -1,-1"});
    REQUIRE(layer.userCount({-1, -1}, 0) == 0);
    REQUIRE(layer.userCount({-1, -1}, 1) == 0);
    REQUIRE(layer.userCount({-1, -1}, 2) == 1);
    REQUIRE(layer.tryGetChunk({-1, -1}, 2));
    REQUIRE(layer.isReady({{-4, -4}, {0, 0}}, 2));
}

TEST_CASE("ChunkBasedDataLayer gates each level on dependency readiness and hides pending chunks") {
    std::vector<std::string> events;
    RecordingChunk::events = &events;
    RecordingLayer layer{{4, 4}, 2, 4, 4};
    auto dependency = std::make_shared<ReadinessLayer>();
    layer.addDependency(1, dependency, LayerDependency{{1, 2}, 3});
    layer.setRequiredBounds({{0, 0}, {4, 4}}, 1);

    layer.updateBounds();
    REQUIRE(events == std::vector<std::string>{"create 0 @ 0,0"});
    REQUIRE(dependency->calls.size() == 1);
    REQUIRE(dependency->calls[0].bounds == GridBounds{{-1, -2}, {5, 6}});
    REQUIRE(dependency->calls[0].level == 3);
    REQUIRE_FALSE(layer.tryGetChunk({0, 0}, 1));
    REQUIRE_FALSE(layer.isReady({{0, 0}, {4, 4}}, 1));

    dependency->ready = true;
    layer.updateBounds();
    REQUIRE(events == std::vector<std::string>{"create 0 @ 0,0", "create 1 @ 0,0"});
    REQUIRE(layer.tryGetChunk({0, 0}, 1));
}

TEST_CASE("ChunkBasedDataLayer is stable for unchanged bounds and downgrades monotonically") {
    std::vector<std::string> events;
    RecordingChunk::events = &events;
    RecordingLayer layer{{4, 4}, 3, 4, 4};
    const GridBounds bounds{{0, 0}, {4, 4}};
    layer.setRequiredBounds(bounds, 2);
    layer.updateBounds();
    events.clear();

    layer.setRequiredBounds(bounds, 2);
    layer.updateBounds();
    REQUIRE(events.empty());
    REQUIRE(layer.userCount({0, 0}, 2) == 1);

    layer.setRequiredBounds(bounds, 0);
    layer.updateBounds();
    REQUIRE(events == std::vector<std::string>{"destroy 2 @ 0,0", "destroy 1 @ 0,0"});
    REQUIRE(layer.userCount({0, 0}, 2) == 0);
    REQUIRE(layer.userCount({0, 0}, 0) == 1);
    REQUIRE(layer.currentLevel({0, 0}) == 0);
}

TEST_CASE("ChunkBasedDataLayer destroys before recycle and invalidates handles across reuse") {
    std::vector<std::string> events;
    RecordingChunk::events = &events;
    RecordingLayer layer{{4, 4}, 1, 1, 1, 2};
    layer.setRequiredBounds({{0, 0}, {4, 4}}, 0);
    layer.updateBounds();
    const auto first = layer.tryGetChunk({0, 0});
    REQUIRE(first);
    auto* firstAddress = first.get();
    const auto firstIncarnation = first.incarnation();
    events.clear();

    layer.clearRequiredBounds();
    layer.updateBounds();
    REQUIRE(events == std::vector<std::string>{"destroy 0 @ 0,0", "reset"});
    REQUIRE_FALSE(first);
    REQUIRE(layer.pooledChunkCount() == 1);

    events.clear();
    layer.setRequiredBounds({{4, 0}, {8, 4}}, 0);
    layer.updateBounds();
    const auto second = layer.tryGetChunk({1, 0});
    REQUIRE(second);
    REQUIRE(second.get() == firstAddress);
    REQUIRE(second.incarnation() != firstIncarnation);
    REQUIRE_FALSE(first);
    REQUIRE(events == std::vector<std::string>{"create 0 @ 1,0"});
}
