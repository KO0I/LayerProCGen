// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <memory>
#include <vector>
#include <layerprocgen/common/bounds.hpp>
#include <layerprocgen/common/point.hpp>
#include <layerprocgen/core/chunk_based_data_layer.hpp>
#include <layerprocgen/core/main_thread_action_queue.hpp>

namespace runevision::layerprocgen::samples {

using ObjectId = std::uint64_t;

class IScene {
public:
    virtual ~IScene() = default;
    [[nodiscard]] virtual ObjectId createCube(common::Point position) = 0;
    virtual void destroyObject(ObjectId id) noexcept = 0;
};

class PointsChunk final : public LayerChunk {
public:
    void create(int level, bool destroy) override;
    void reset() noexcept;
    [[nodiscard]] const std::vector<common::Point>& points() const noexcept { return points_; }

private:
    std::vector<common::Point> points_;
};

class PointsLayer final : public ChunkBasedDataLayer<PointsChunk> {
public:
    PointsLayer();
    [[nodiscard]] std::vector<common::Point> pointsInBounds(common::GridBounds bounds) const;

private:
    ShutdownGuard shutdownGuard_;
};

class PointsSpawningChunk final : public LayerChunk {
public:
    void create(int level, bool destroy) override;
    void reset() noexcept;

private:
    friend class PointsSpawningLayer;
    struct SpawnGroup;
    void bind(PointsLayer& points, IScene& scene, MainThreadActionQueue& queue) noexcept;
    PointsLayer* points_{};
    IScene* scene_{};
    MainThreadActionQueue* queue_{};
    std::shared_ptr<SpawnGroup> group_;
};

class PointsSpawningLayer final : public ChunkBasedDataLayer<PointsSpawningChunk> {
public:
    PointsSpawningLayer(std::shared_ptr<PointsLayer> points, IScene& scene,
                        MainThreadActionQueue& queue);

protected:
    void prepareChunk(PointsSpawningChunk& chunk) noexcept override;

private:
    std::shared_ptr<PointsLayer> points_;
    IScene& scene_;
    MainThreadActionQueue& queue_;
    ShutdownGuard shutdownGuard_;
};

}
