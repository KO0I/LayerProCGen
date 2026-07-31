// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#include <algorithm>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <layerprocgen/samples/simple_layers.hpp>

namespace {
using runevision::common::Point;
using namespace runevision::layerprocgen;
using namespace runevision::layerprocgen::samples;

class HeadlessScene final : public IScene {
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

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}
}

int main() try {
    auto points = std::make_shared<PointsLayer>();
    HeadlessScene scene;
    MainThreadActionQueue queue;
    PointsSpawningLayer spawning(points, scene, queue);
    constexpr runevision::common::GridBounds area{{-300, -300}, {0, 0}};
    const std::vector<Point> negativeGolden{{-253, -152}, {-244, -68}, {-224, -151}, {-73, -269}};
    const std::vector<Point> positiveGolden{{92, 167}, {130, 196}, {245, 277}, {247, 2}};

    auto levelZero = spawning.request(area, 0);
    (void)queue.process(1000);
    require(scene.positions() == negativeGolden, "negative-coordinate level-zero golden mismatch");
    const auto baseChunks = spawning.activeChunkCount();

    auto levelOne = spawning.request(area, 1);
    (void)queue.process(1000);
    const auto detailedObjects = scene.positions().size();
    require(spawning.currentLevel({-1, -1}) == 1, "level-one chunk was not created");
    require(detailedObjects > negativeGolden.size(), "level-one request did not expand lower-level coverage");

    levelOne.release();
    (void)queue.process(1000);
    require(spawning.activeChunkCount() == baseChunks, "level-one chunks were not destroyed");
    require(scene.positions() == negativeGolden, "downgrade did not restore the golden level-zero scene");

    auto moved = spawning.request({{0, 0}, {300, 300}}, 0);
    (void)queue.process(1000);
    levelZero.release();
    (void)queue.process(1000);
    require(scene.positions() == positiveGolden, "moving the request retained out-of-range objects");

    moved.release();
    (void)queue.process(1000);
    require(scene.positions().empty(), "released scene objects survived");
    require(points->activeChunkCount() == 0, "released dependency chunks survived");

    auto pending = spawning.request(area, 1);
    spawning.shutdown();
    pending.release();
    (void)queue.process(10000);
    require(scene.positions().empty(), "shutdown allowed delayed creation");
    require(points->activeChunkCount() == 0, "shutdown retained dependency chunks");
    points->shutdown();

    std::cout << "golden_level0_objects=" << negativeGolden.size() << '\n'
              << "level1_objects=" << detailedObjects << '\n'
              << "active_after_shutdown=" << spawning.activeChunkCount() << '\n'
              << "headless_simple=PASS\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "headless_simple=FAIL: " << error.what() << '\n';
    return 1;
}
