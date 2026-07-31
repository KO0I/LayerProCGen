#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <layerprocgen/core/chunk_based_data_layer.hpp>

using namespace runevision::common;
using namespace runevision::layerprocgen;

namespace {
struct ProbeChunk final : LayerChunk {
    inline static std::function<void(ProbeChunk&, int, bool)> callback;
    void create(int level, bool destroy) override {
        if (callback) callback(*this, level, destroy);
    }
    void reset() {}
};
using ProbeLayer = ChunkBasedDataLayer<ProbeChunk>;

struct ThrowChunk final : LayerChunk {
    inline static bool failNextCreate{};
    void create(int, bool destroy) override {
        if (!destroy && std::exchange(failNextCreate, false))
            throw std::runtime_error("injected create failure");
    }
    void reset() {}
};
using ThrowLayer = ChunkBasedDataLayer<ThrowChunk>;

struct AliveFlag {
    explicit AliveFlag(bool& target) : value(target) { value = true; }
    ~AliveFlag() { value = false; }
    bool& value;
};

class GuardedLayer final : public ProbeLayer {
public:
    GuardedLayer(bool& stateAlive, bool& sawAlive)
        : ProbeLayer({4, 4}, 1, 4, 4), state(stateAlive), callbackSawAlive(sawAlive),
          shutdownGuard(makeShutdownGuard()) {
        ProbeChunk::callback = [this](ProbeChunk&, int, bool destroy) {
            if (destroy) this->callbackSawAlive = state.value;
        };
    }
private:
    AliveFlag state;
    bool& callbackSawAlive;
    ShutdownGuard shutdownGuard;
};
}

TEST_CASE("recursive external providers are retained transitively and released after destroy") {
    ProbeChunk::callback = {};
    auto bottom = std::make_shared<ProbeLayer>(Point{4, 4}, 1, 8, 8);
    auto middle = std::make_shared<ProbeLayer>(Point{4, 4}, 1, 8, 8);
    ProbeLayer top{{4, 4}, 1, 8, 8};
    middle->addDependency(0, bottom, LayerDependency{{0, 0}, 0});
    top.addDependency(0, middle, LayerDependency{{0, 0}, 0});

    auto first = top.request({{0, 0}, {4, 4}}, 0);
    auto duplicate = top.request({{0, 0}, {4, 4}}, 0);
    REQUIRE(top.userCount({0, 0}, 0) == 2);
    REQUIRE(middle->userCount({0, 0}, 0) == 1);
    REQUIRE(bottom->userCount({0, 0}, 0) == 1);

    first.release();
    REQUIRE(top.userCount({0, 0}, 0) == 1);
    REQUIRE(middle->userCount({0, 0}, 0) == 1);
    duplicate.release();
    REQUIRE(top.currentLevel({0, 0}) == -1);
    REQUIRE(middle->currentLevel({0, 0}) == -1);
    REQUIRE(bottom->currentLevel({0, 0}) == -1);
}

TEST_CASE("higher levels retain the expanded lower-level internal acquisition") {
    ProbeChunk::callback = {};
    ProbeLayer layer{{4, 4}, 2, 8, 8};
    auto request = layer.request({{0, 0}, {4, 4}}, 1);

    REQUIRE(layer.userCount({0, 0}, 1) == 1);
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            REQUIRE(layer.userCount({x, y}, 0) == 1);

    request.release();
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            INFO("remaining index " << x << "," << y);
            REQUIRE(layer.currentLevel({x, y}) == -1);
            REQUIRE(layer.userCount({x, y}, 0) == 0);
        }
    }
    REQUIRE(layer.activeChunkCount() == 0);
}

TEST_CASE("overlapping root requests have independent exact user counts") {
    ProbeChunk::callback = {};
    ProbeLayer layer{{4, 4}, 1, 8, 8};
    auto left = layer.request({{0, 0}, {8, 4}}, 0);
    auto right = layer.request({{4, 0}, {12, 4}}, 0);
    REQUIRE(layer.userCount({0, 0}, 0) == 1);
    REQUIRE(layer.userCount({1, 0}, 0) == 2);
    REQUIRE(layer.userCount({2, 0}, 0) == 1);

    left.release();
    REQUIRE(layer.currentLevel({0, 0}) == -1);
    REQUIRE(layer.userCount({1, 0}, 0) == 1);
    REQUIRE(layer.userCount({2, 0}, 0) == 1);
    right.release();
    REQUIRE(layer.activeChunkCount() == 0);
}

TEST_CASE("callbacks observe C sharp publish and teardown sequencing") {
    auto provider = std::make_shared<ProbeLayer>(Point{4, 4}, 1, 4, 4);
    ProbeLayer consumer{{4, 4}, 1, 4, 4};
    consumer.addDependency(0, provider, LayerDependency{{0, 0}, 0});
    std::vector<std::string> observations;
    ProbeChunk::callback = [&](ProbeChunk& chunk, int, bool destroy) {
        if (&chunk == consumer.tryGetChunk({0, 0}).get() || consumer.activeChunkCount() != 0) {
            observations.push_back(std::string(destroy ? "destroy:" : "create:") +
                std::to_string(consumer.currentLevel({0, 0})) + ":" +
                std::to_string(provider->userCount({0, 0}, 0)));
        }
    };

    auto request = consumer.request({{0, 0}, {4, 4}}, 0);
    REQUIRE(observations.back() == "create:-1:1");
    REQUIRE(consumer.currentLevel({0, 0}) == 0);
    observations.clear();
    request.release();
    REQUIRE(observations.front() == "destroy:-1:1");
    REQUIRE(provider->currentLevel({0, 0}) == -1);
}

TEST_CASE("destroy callback shutdown waits until active record frames unwind") {
    ProbeChunk::callback = {};
    ProbeLayer layer{{4, 4}, 1, 4, 4};
    auto request = layer.request({{0, 0}, {4, 4}}, 0);
    int destroys = 0;
    ProbeChunk::callback = [&](ProbeChunk&, int, bool destroy) {
        if (destroy) {
            ++destroys;
            layer.shutdown();
        }
    };

    request.release();

    REQUIRE(destroys == 1);
    REQUIRE(layer.activeChunkCount() == 0);
    REQUIRE_THROWS_AS(layer.request({{0, 0}, {4, 4}}, 0), std::logic_error);
}

TEST_CASE("destroy callback retained request owns recreated level and providers") {
    ProbeChunk::callback = {};
    auto provider = std::make_shared<ProbeLayer>(Point{4, 4}, 1, 4, 4);
    ProbeLayer layer{{4, 4}, 1, 4, 4};
    layer.addDependency(0, provider, LayerDependency{{0, 0}, 0});
    auto outer = layer.request({{0, 0}, {4, 4}}, 0);
    auto* const outerChunk = layer.tryGetChunk({0, 0}).get();
    LayerRequest nested;
    ProbeChunk::callback = [&](ProbeChunk& chunk, int, bool destroy) {
        if (destroy && &chunk == outerChunk && !nested)
            nested = layer.request({{0, 0}, {4, 4}}, 0);
    };

    outer.release();

    REQUIRE(static_cast<bool>(nested));
    REQUIRE(layer.activeChunkCount() == 1);
    REQUIRE(layer.currentLevel({0, 0}) == 0);
    REQUIRE(layer.userCount({0, 0}, 0) == 1);
    REQUIRE(provider->currentLevel({0, 0}) == 0);
    REQUIRE(provider->userCount({0, 0}, 0) == 1);

    ProbeChunk::callback = {};
    nested.release();
    REQUIRE(layer.activeChunkCount() == 0);
    REQUIRE(provider->activeChunkCount() == 0);
}

TEST_CASE("failed creation rolls back root and provider acquisitions") {
    ProbeChunk::callback = {};
    auto provider = std::make_shared<ProbeLayer>(Point{4, 4}, 1, 4, 4);
    ThrowLayer consumer{{4, 4}, 1, 4, 4};
    consumer.addDependency(0, provider, LayerDependency{{0, 0}, 0});
    ThrowChunk::failNextCreate = true;

    REQUIRE_THROWS_AS(consumer.request({{0, 0}, {4, 4}}, 0), std::runtime_error);
    REQUIRE(consumer.activeChunkCount() == 0);
    REQUIRE(provider->activeChunkCount() == 0);

    auto retry = consumer.request({{0, 0}, {4, 4}}, 0);
    REQUIRE(consumer.userCount({0, 0}, 0) == 1);
    retry.release();
}

TEST_CASE("handles and request tokens are safe after owner destruction") {
    ProbeChunk::callback = {};
    ChunkHandle<ProbeChunk> handle;
    LayerRequest request;
    {
        auto layer = std::make_unique<ProbeLayer>(Point{4, 4}, 1, 4, 4);
        request = layer->request({{0, 0}, {4, 4}}, 0);
        handle = layer->tryGetChunk({0, 0});
        REQUIRE(handle);
    }
    REQUIRE_FALSE(handle);
    REQUIRE(handle.get() == nullptr);
    REQUIRE_NOTHROW(request.release());
}

TEST_CASE("derived-owned shutdown guard runs callbacks before derived state dies") {
    ProbeChunk::callback = {};
    bool stateAlive = false;
    bool callbackSawAlive = false;
    LayerRequest survivingRequest;
    {
        GuardedLayer layer(stateAlive, callbackSawAlive);
        survivingRequest = layer.request({{0, 0}, {4, 4}}, 0);
        REQUIRE(stateAlive);
        REQUIRE_FALSE(callbackSawAlive);
    }
    REQUIRE(callbackSawAlive);
    REQUIRE_FALSE(stateAlive);
    ProbeChunk::callback = {};
    REQUIRE_NOTHROW(survivingRequest.release());
}

TEST_CASE("user-count boundaries throw transactionally and releases are idempotent") {
    ProbeChunk::callback = {};
    ProbeLayer layer{{4, 4}, 1, 4, 4, 3, 1};
    auto first = layer.request({{0, 0}, {4, 4}}, 0);
    REQUIRE_THROWS_AS(layer.request({{0, 0}, {4, 4}}, 0), std::overflow_error);
    REQUIRE(layer.userCount({0, 0}, 0) == 1);
    first.release();
    REQUIRE_NOTHROW(first.release());
    REQUIRE(layer.activeChunkCount() == 0);
    REQUIRE_THROWS_AS(layer.request({{0, 0}, {4, 4}}, 1), std::out_of_range);
}
