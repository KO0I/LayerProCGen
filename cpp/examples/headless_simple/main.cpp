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
    const std::vector<Point> negativeSourceDerived{{-253, -152}, {-244, -68}, {-224, -151}, {-73, -269}};
    const std::vector<Point> positiveSourceDerived{{92, 167}, {130, 196}, {245, 277}, {247, 2}};

    auto near = spawning.request(area, 0);
    (void)queue.process(1000);
    require(scene.positions() == negativeSourceDerived, "negative-coordinate source-derived vector mismatch");
    const auto baseChunks = spawning.activeChunkCount();

    auto overlapping = spawning.request(area, 0);
    require(queue.process(1000) == 0, "overlapping request duplicated scene creation");
    near.release();
    require(queue.process(1000) == 0, "retained overlap queued premature destruction");
    require(spawning.activeChunkCount() == baseChunks, "overlapping request did not retain chunks");
    require(scene.positions() == negativeSourceDerived, "overlapping request changed the retained scene");

    auto moved = spawning.request({{0, 0}, {300, 300}}, 0);
    (void)queue.process(1000);
    overlapping.release();
    (void)queue.process(1000);
    require(scene.positions() == positiveSourceDerived, "moving the request retained out-of-range objects");

    moved.release();
    (void)queue.process(1000);
    require(scene.positions().empty(), "released scene objects survived");
    require(points->activeChunkCount() == 0, "released dependency chunks survived");

    auto pending = spawning.request(area, 0);
    spawning.shutdown();
    pending.release();
    (void)queue.process(10000);
    require(scene.positions().empty(), "shutdown did not drain delayed creation and destruction");
    require(points->activeChunkCount() == 0, "shutdown retained dependency chunks");
    points->shutdown();

    std::cout << "source_derived_negative_objects=" << negativeSourceDerived.size() << '\n'
              << "retained_overlap_chunks=" << baseChunks << '\n'
              << "active_after_shutdown=" << spawning.activeChunkCount() << '\n'
              << "headless_simple=PASS\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "headless_simple=FAIL: " << error.what() << '\n';
    return 1;
}
