#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>
#include <layerprocgen/samples/simple_layers.hpp>

using runevision::common::GridBounds;
using runevision::common::Point;
using namespace runevision::layerprocgen;
using namespace runevision::layerprocgen::samples;

namespace {
class RecordingScene final : public IScene {
public:
    ObjectId createCube(Point position) override {
        const auto id = nextId_++;
        objects_.emplace(id, position);
        return id;
    }

    void destroyObject(ObjectId id) noexcept override { objects_.erase(id); }

    [[nodiscard]] std::vector<Point> positions() const {
        std::vector<Point> result;
        result.reserve(objects_.size());
        for (const auto& [id, position] : objects_) {
            (void)id;
            result.push_back(position);
        }
        std::ranges::sort(result);
        return result;
    }

private:
    ObjectId nextId_{1};
    std::map<ObjectId, Point> objects_;
};

const std::vector<Point> originGolden{{92, 167}, {130, 196}, {247, 2}};
const std::vector<Point> negativeSpawnGolden{{-253, -152}, {-244, -68}, {-224, -151}, {-73, -269}};
const std::vector<Point> positiveSpawnGolden{{92, 167}, {130, 196}, {245, 277}, {247, 2}};
}

TEST_CASE("simple points preserve C sharp golden values at positive and negative chunks") {
    PointsLayer points;
    auto positive = points.request({{0, 0}, {256, 256}}, 0);
    auto negative = points.request({{-256, -256}, {0, 0}}, 0);

    auto origin = points.pointsInBounds({{0, 0}, {256, 256}});
    std::ranges::sort(origin);
    REQUIRE(origin == originGolden);

    auto belowZero = points.pointsInBounds({{-256, -256}, {0, 0}});
    std::ranges::sort(belowZero);
    REQUIRE(belowZero == std::vector<Point>{{-253, -152}, {-244, -68}, {-224, -151}});
}

TEST_CASE("dependent sample requests stream multiple levels and destroy moved out objects") {
    auto points = std::make_shared<PointsLayer>();
    RecordingScene scene;
    MainThreadActionQueue queue;
    PointsSpawningLayer spawning(points, scene, queue);
    const GridBounds negativeBounds{{-300, -300}, {0, 0}};

    auto near = spawning.request(negativeBounds, 0);
    REQUIRE(points->isReady(negativeBounds, 0));
    REQUIRE(scene.positions().empty());
    REQUIRE(queue.process(1000) == negativeSpawnGolden.size());
    REQUIRE(scene.positions() == negativeSpawnGolden);
    const auto baselineChunks = spawning.activeChunkCount();

    auto detailed = spawning.request(negativeBounds, 1);
    REQUIRE(spawning.currentLevel({-1, -1}) == 1);
    REQUIRE(spawning.activeChunkCount() > baselineChunks);
    REQUIRE(queue.process(1000) > 0);
    REQUIRE(scene.positions().size() > negativeSpawnGolden.size());

    detailed.release();
    REQUIRE(queue.process(1000) > 0);
    REQUIRE(spawning.activeChunkCount() == baselineChunks);
    REQUIRE(scene.positions() == negativeSpawnGolden);

    auto moved = spawning.request({{0, 0}, {300, 300}}, 0);
    REQUIRE(queue.process(1000) == positiveSpawnGolden.size());
    near.release();
    REQUIRE(queue.process(1000) > 0);
    REQUIRE(scene.positions() == positiveSpawnGolden);
    REQUIRE(spawning.activeChunkCount() == 1);

    moved.release();
    REQUIRE(queue.process(1000) > 0);
    REQUIRE(scene.positions().empty());
    REQUIRE(spawning.activeChunkCount() == 0);
    REQUIRE(points->activeChunkCount() == 0);
}

TEST_CASE("sample shutdown invalidates delayed creation and safely drains dependencies") {
    auto points = std::make_shared<PointsLayer>();
    RecordingScene scene;
    MainThreadActionQueue queue;
    PointsSpawningLayer spawning(points, scene, queue);

    auto request = spawning.request({{-300, -300}, {0, 0}}, 1);
    REQUIRE(queue.queueCount() > 0);
    spawning.shutdown();
    REQUIRE(spawning.activeChunkCount() == 0);
    REQUIRE(points->activeChunkCount() == 0);
    REQUIRE_NOTHROW(request.release());
    REQUIRE(queue.process(10000) > 0);
    REQUIRE(scene.positions().empty());
    REQUIRE_THROWS_AS(spawning.request({{0, 0}, {1, 1}}, 0), std::logic_error);

    points->shutdown();
}
