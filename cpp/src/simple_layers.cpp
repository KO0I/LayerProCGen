// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#include <layerprocgen/samples/simple_layers.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <layerprocgen/common/random_hash.hpp>

namespace runevision::layerprocgen::samples {
namespace {
constexpr common::Point pointsChunkSize{256, 256};
constexpr common::Point spawningChunkSize{300, 300};
constexpr std::uint32_t pointSeed = 1234U;

[[nodiscard]] common::GridBounds chunkBounds(common::Point index,
                                               common::Point size) noexcept {
    const common::Point minimum{
        common::Point::wrappedMultiply(index.x, size.x),
        common::Point::wrappedMultiply(index.y, size.y)};
    return {minimum, minimum + size};
}

[[nodiscard]] std::int32_t coordinateInRange(const common::RandomHash& random,
                                              std::int32_t minimum,
                                              std::int32_t extent,
                                              common::Point index,
                                              std::int32_t salt) noexcept {
    const auto value = random.hash({static_cast<std::uint32_t>(index.x),
                                    static_cast<std::uint32_t>(index.y),
                                    static_cast<std::uint32_t>(salt)});
    return common::Point::wrappedAdd(
        minimum, static_cast<std::int32_t>(value % static_cast<std::uint32_t>(extent)));
}
}

void PointsChunk::create(int level, bool destroy) {
    if (level != 0) return;
    if (destroy) {
        points_.clear();
        return;
    }

    const auto bounds = chunkBounds(index(), pointsChunkSize);
    const common::RandomHash random{pointSeed};
    points_.reserve(3);
    for (std::int32_t i = 0; i < 3; ++i) {
        points_.push_back({
            coordinateInRange(random, bounds.min.x, pointsChunkSize.x, index(), i * 2),
            coordinateInRange(random, bounds.min.y, pointsChunkSize.y, index(), i * 2 + 1)});
    }
}

void PointsChunk::reset() noexcept { points_.clear(); }

PointsLayer::PointsLayer()
    : ChunkBasedDataLayer(pointsChunkSize, 1), shutdownGuard_(makeShutdownGuard()) {}

std::vector<common::Point> PointsLayer::pointsInBounds(common::GridBounds bounds) const {
    std::vector<common::Point> result;
    const auto chunkIndices = bounds.divided(pointsChunkSize);
    for (std::int32_t x = chunkIndices.min.x; x < chunkIndices.max.x; ++x) {
        for (std::int32_t y = chunkIndices.min.y; y < chunkIndices.max.y; ++y) {
            const auto chunk = tryGetChunk({x, y});
            if (!chunk) continue;
            for (const auto point : chunk->points()) {
                if (bounds.contains(point)) result.push_back(point);
            }
        }
    }
    return result;
}

struct PointsSpawningChunk::SpawnGroup {
    IScene* scene{};
    bool active{true};
    std::vector<ObjectId> objects;
};

void PointsSpawningChunk::bind(PointsLayer& points, IScene& scene,
                               MainThreadActionQueue& queue) noexcept {
    points_ = &points;
    scene_ = &scene;
    queue_ = &queue;
}

void PointsSpawningChunk::create(int level, bool destroy) {
    if (level != 0) return;
    if (!points_ || !scene_ || !queue_)
        throw std::logic_error("spawning chunk is not bound to its layer services");

    if (destroy) {
        if (!group_) return;
        group_->active = false;
        auto group = std::exchange(group_, {});
        queue_->enqueueFastTrack([group = std::move(group)] {
            for (const auto id : group->objects) group->scene->destroyObject(id);
            group->objects.clear();
        });
        return;
    }

    group_ = std::make_shared<SpawnGroup>();
    group_->scene = scene_;
    const auto points = points_->pointsInBounds(chunkBounds(index(), spawningChunkSize));
    for (const auto point : points) {
        std::weak_ptr<SpawnGroup> group = group_;
        queue_->enqueue([group = std::move(group), point] {
            const auto retained = group.lock();
            if (!retained || !retained->active) return;
            retained->objects.push_back(retained->scene->createCube(point));
        });
    }
}

void PointsSpawningChunk::reset() noexcept {
    points_ = nullptr;
    scene_ = nullptr;
    queue_ = nullptr;
    group_.reset();
}

PointsSpawningLayer::PointsSpawningLayer(std::shared_ptr<PointsLayer> points,
                                         IScene& scene,
                                         MainThreadActionQueue& queue)
    : ChunkBasedDataLayer(spawningChunkSize, 2), points_(std::move(points)),
      scene_(scene), queue_(queue), shutdownGuard_(makeShutdownGuard()) {
    if (!points_) throw std::invalid_argument("points layer cannot be null");
    addDependency(0, points_, LayerDependency{{0, 0}, 0});
    addDependency(1, points_, LayerDependency{{0, 0}, 0});
}

void PointsSpawningLayer::prepareChunk(PointsSpawningChunk& chunk) noexcept {
    chunk.bind(*points_, scene_, queue_);
}

}
