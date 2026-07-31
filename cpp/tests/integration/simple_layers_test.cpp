#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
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
        events_.push_back(id);
        return id;
    }

    void destroyObject(ObjectId id) noexcept override {
        objects_.erase(id);
        events_.push_back(-static_cast<std::int64_t>(id));
    }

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

    [[nodiscard]] const std::vector<std::int64_t>& events() const noexcept { return events_; }

private:
    ObjectId nextId_{1};
    std::map<ObjectId, Point> objects_;
    std::vector<std::int64_t> events_;
};

class BlockingScene final : public IScene {
public:
    ObjectId createCube(Point) override {
        std::unique_lock lock(mutex_);
        const auto id = nextId_++;
        events_.push_back(static_cast<std::int64_t>(id));
        if (id == 1) {
            firstCreateEntered_.set_value();
            lock.unlock();
            continueFirstCreateFuture_.wait();
        }
        return id;
    }

    void destroyObject(ObjectId id) noexcept override {
        std::scoped_lock lock(mutex_);
        events_.push_back(-static_cast<std::int64_t>(id));
    }

    void waitForFirstCreate() { firstCreateEntered_.get_future().wait(); }
    void continueFirstCreate() { continueFirstCreate_.set_value(); }

    [[nodiscard]] std::vector<std::int64_t> events() const {
        std::scoped_lock lock(mutex_);
        return events_;
    }

private:
    mutable std::mutex mutex_;
    ObjectId nextId_{1};
    std::vector<std::int64_t> events_;
    std::promise<void> firstCreateEntered_;
    std::promise<void> continueFirstCreate_;
    std::shared_future<void> continueFirstCreateFuture_{continueFirstCreate_.get_future()};
};

const std::vector<Point> originSourceDerived{{92, 167}, {130, 196}, {247, 2}};
const std::vector<Point> negativeSpawnSourceDerived{{-253, -152}, {-244, -68}, {-224, -151}, {-73, -269}};
const std::vector<Point> positiveSpawnSourceDerived{{92, 167}, {130, 196}, {245, 277}, {247, 2}};
}

TEST_CASE("simple points match source-derived vectors at positive and negative chunks") {
    PointsLayer points;
    auto positive = points.request({{0, 0}, {256, 256}}, 0);
    auto negative = points.request({{-256, -256}, {0, 0}}, 0);

    auto origin = points.pointsInBounds({{0, 0}, {256, 256}});
    std::ranges::sort(origin);
    REQUIRE(origin == originSourceDerived);

    auto belowZero = points.pointsInBounds({{-256, -256}, {0, 0}});
    std::ranges::sort(belowZero);
    REQUIRE(belowZero == std::vector<Point>{{-253, -152}, {-244, -68}, {-224, -151}});
}

TEST_CASE("one-level spawning requests retain overlap and destroy moved-out objects") {
    auto points = std::make_shared<PointsLayer>();
    RecordingScene scene;
    MainThreadActionQueue queue;
    PointsSpawningLayer spawning(points, scene, queue);
    const GridBounds negativeBounds{{-300, -300}, {0, 0}};

    auto near = spawning.request(negativeBounds, 0);
    REQUIRE(points->isReady(negativeBounds, 0));
    REQUIRE(scene.positions().empty());
    REQUIRE(queue.process(1000) == negativeSpawnSourceDerived.size());
    REQUIRE(scene.positions() == negativeSpawnSourceDerived);
    const auto baselineChunks = spawning.activeChunkCount();

    REQUIRE_THROWS_AS(spawning.request(negativeBounds, 1), std::out_of_range);

    auto overlapping = spawning.request(negativeBounds, 0);
    REQUIRE(spawning.activeChunkCount() == baselineChunks);
    REQUIRE(queue.process(1000) == 0);
    near.release();
    REQUIRE(spawning.activeChunkCount() == baselineChunks);
    REQUIRE(queue.process(1000) == 0);
    REQUIRE(scene.positions() == negativeSpawnSourceDerived);

    auto moved = spawning.request({{0, 0}, {300, 300}}, 0);
    REQUIRE(queue.process(1000) == positiveSpawnSourceDerived.size());
    overlapping.release();
    REQUIRE(queue.process(1000) > 0);
    REQUIRE(scene.positions() == positiveSpawnSourceDerived);
    REQUIRE(spawning.activeChunkCount() == 1);

    moved.release();
    REQUIRE(queue.process(1000) > 0);
    REQUIRE(scene.positions().empty());
    REQUIRE(spawning.activeChunkCount() == 0);
    REQUIRE(points->activeChunkCount() == 0);
}

TEST_CASE("queued spawning preserves create-before-destroy FIFO when released before processing") {
    auto points = std::make_shared<PointsLayer>();
    RecordingScene scene;
    MainThreadActionQueue queue;
    PointsSpawningLayer spawning(points, scene, queue);

    auto request = spawning.request({{-300, -300}, {0, 0}}, 0);
    request.release();
    REQUIRE(queue.process(10000) == negativeSpawnSourceDerived.size() + 1);
    REQUIRE(scene.events() == std::vector<std::int64_t>{1, 2, 3, 4, -1, -2, -3, -4});
    REQUIRE(scene.positions().empty());
}

TEST_CASE("spawning teardown is safe while the queue consumer is creating objects") {
    auto points = std::make_shared<PointsLayer>();
    BlockingScene scene;
    MainThreadActionQueue queue;
    PointsSpawningLayer spawning(points, scene, queue);

    auto request = spawning.request({{-300, -300}, {0, 0}}, 0);
    std::jthread consumer([&] { (void)queue.process(10000); });
    scene.waitForFirstCreate();
    request.release();
    scene.continueFirstCreate();
    consumer.join();

    REQUIRE(scene.events() == std::vector<std::int64_t>{1, 2, 3, 4, -1, -2, -3, -4});
    REQUIRE(queue.idle());
}

TEST_CASE("sample shutdown drains delayed creation and dependencies in FIFO order") {
    auto points = std::make_shared<PointsLayer>();
    RecordingScene scene;
    MainThreadActionQueue queue;
    PointsSpawningLayer spawning(points, scene, queue);

    auto request = spawning.request({{-300, -300}, {0, 0}}, 0);
    REQUIRE(queue.queueCount() > 0);
    spawning.shutdown();
    REQUIRE(spawning.activeChunkCount() == 0);
    REQUIRE(points->activeChunkCount() == 0);
    REQUIRE_NOTHROW(request.release());
    REQUIRE(queue.process(10000) > 0);
    REQUIRE(scene.positions().empty());
    REQUIRE(scene.events() == std::vector<std::int64_t>{1, 2, 3, 4, -1, -2, -3, -4});
    REQUIRE_THROWS_AS(spawning.request({{0, 0}, {1, 1}}, 0), std::logic_error);

    points->shutdown();
}
