// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>
#include <layerprocgen/common/bounds.hpp>
#include <layerprocgen/common/coordinate.hpp>
#include <layerprocgen/common/point.hpp>
#include <layerprocgen/core/abstract_data_layer.hpp>
#include <layerprocgen/core/dependency.hpp>
#include <layerprocgen/core/layer_chunk.hpp>
#include <layerprocgen/core/object_pool.hpp>
#include <layerprocgen/core/rolling_grid.hpp>

namespace runevision::layerprocgen {

template<class ChunkT>
class ChunkHandle {
public:
    ChunkHandle() = default;
    explicit operator bool() const noexcept { return get() != nullptr; }
    [[nodiscard]] ChunkT* get() const noexcept {
        return chunk_ != nullptr && chunk_->isCurrent(incarnation_) ? chunk_ : nullptr;
    }
    [[nodiscard]] ChunkT& operator*() const { return *checked(); }
    [[nodiscard]] ChunkT* operator->() const { return checked(); }
    [[nodiscard]] std::uint64_t incarnation() const noexcept { return incarnation_; }

private:
    template<class>
    friend class ChunkBasedDataLayer;
    ChunkHandle(ChunkT* chunk, std::uint64_t incarnation) noexcept
        : chunk_(chunk), incarnation_(incarnation) {}
    [[nodiscard]] ChunkT* checked() const {
        if (auto* chunk = get()) return chunk;
        throw std::logic_error("stale chunk handle");
    }

    ChunkT* chunk_{};
    std::uint64_t incarnation_{};
};

// A deterministic, synchronous chunk lifecycle. One required bounds request is
// reconciled per update; no work is queued and no worker threads are involved.
template<class ChunkT>
class ChunkBasedDataLayer : public AbstractDataLayer {
    static_assert(std::is_base_of_v<LayerChunk, ChunkT>);

public:
    ChunkBasedDataLayer(common::Point chunkSize, int levelCount,
                        std::int32_t rollingGridWidth = 32,
                        std::int32_t rollingGridHeight = 0,
                        std::size_t rollingGridMaxOverlap = 3)
        : chunkSize_(chunkSize), levelCount_(levelCount),
          chunks_(rollingGridWidth,
                  rollingGridHeight == 0 ? rollingGridWidth : rollingGridHeight,
                  rollingGridMaxOverlap),
          dependencies_(checkedLevelCount(levelCount)) {
        if (chunkSize.x <= 0 || chunkSize.y <= 0)
            throw std::invalid_argument("chunk size must be positive");
    }

    ~ChunkBasedDataLayer() override { shutdown(); }
    ChunkBasedDataLayer(const ChunkBasedDataLayer&) = delete;
    ChunkBasedDataLayer& operator=(const ChunkBasedDataLayer&) = delete;

    [[nodiscard]] common::Point worldToChunk(common::Point world) const noexcept {
        return {common::floor_div(world.x, chunkSize_.x),
                common::floor_div(world.y, chunkSize_.y)};
    }

    void setRequiredBounds(common::GridBounds bounds, int level) {
        validateLevel(level);
        pendingRequest_ = Request{bounds, level};
    }

    void clearRequiredBounds() noexcept { pendingRequest_.reset(); }

    void addDependency(int ownLevel, const std::shared_ptr<AbstractDataLayer>& layer,
                       LayerDependency dependency) {
        validateLevel(ownLevel);
        if (!layer) throw std::invalid_argument("dependency layer cannot be null");
        dependencies_[static_cast<std::size_t>(ownLevel)].push_back({layer, std::move(dependency)});
    }

    void updateBounds() override {
        if (shutdown_) return;
        const auto desired = buildDesiredRequest();
        reconcileUsers(desired);
        requested_ = desired;
        reconcileLevels();
    }

    [[nodiscard]] ChunkHandle<ChunkT> tryGetChunk(common::Point index,
                                                   int minimumLevel = 0) const {
        validateLevel(minimumLevel);
        const auto record = chunks_.get(index);
        if (!record || (*record)->level < minimumLevel) return {};
        auto* chunk = (*record)->chunk.get();
        return {chunk, chunk->incarnation()};
    }

    [[nodiscard]] bool isReady(const common::GridBounds& worldBounds,
                               int level) const override {
        validateLevel(level);
        const auto indices = worldBounds.divided(chunkSize_);
        if (indices.empty()) return true;
        for (std::int32_t x = indices.min.x; x < indices.max.x; ++x) {
            for (std::int32_t y = indices.min.y; y < indices.max.y; ++y) {
                const auto record = chunks_.get({x, y});
                if (!record || (*record)->level < level) return false;
            }
        }
        return true;
    }

    [[nodiscard]] int currentLevel(common::Point index) const noexcept {
        const auto record = chunks_.get(index);
        return record ? (*record)->level : -1;
    }

    [[nodiscard]] std::size_t userCount(common::Point index, int level) const {
        validateLevel(level);
        const auto record = chunks_.get(index);
        return record ? (*record)->users[static_cast<std::size_t>(level)] : 0;
    }

    [[nodiscard]] std::size_t activeChunkCount() const noexcept { return records_.size(); }
    [[nodiscard]] std::size_t pooledChunkCount() const { return pool_.inactiveCount(); }

    void shutdown() noexcept override {
        if (shutdown_) return;
        pendingRequest_.reset();
        requested_.clear();
        for (auto& [index, record] : records_) {
            (void)index;
            for (int level = record->level; level >= 0; --level) {
                try { record->chunk->create(level, true); } catch (...) {}
            }
            record->level = -1;
        }
        while (!records_.empty()) recycle(records_.begin()->first);
        shutdown_ = true;
    }

private:
    struct Request {
        common::GridBounds bounds;
        int level;
    };
    struct Dependency {
        std::weak_ptr<AbstractDataLayer> layer;
        LayerDependency specification;
    };
    struct Record {
        explicit Record(std::unique_ptr<ChunkT> value, std::size_t levels)
            : chunk(std::move(value)), users(levels) {}
        std::unique_ptr<ChunkT> chunk;
        std::vector<std::size_t> users;
        int level{-1};
    };
    using DesiredMap = std::map<common::Point, int>;

    static std::size_t checkedLevelCount(int levelCount) {
        if (levelCount <= 0) throw std::invalid_argument("level count must be positive");
        return static_cast<std::size_t>(levelCount);
    }

    void validateLevel(int level) const {
        if (level < 0 || level >= levelCount_) throw std::out_of_range("chunk level is out of range");
    }

    [[nodiscard]] DesiredMap buildDesiredRequest() const {
        DesiredMap desired;
        if (!pendingRequest_) return desired;
        const auto indices = pendingRequest_->bounds.divided(chunkSize_);
        for (std::int32_t x = indices.min.x; x < indices.max.x; ++x)
            for (std::int32_t y = indices.min.y; y < indices.max.y; ++y)
                desired.emplace(common::Point{x, y}, pendingRequest_->level);
        return desired;
    }

    Record& ensureRecord(common::Point index) {
        if (const auto existing = records_.find(index); existing != records_.end()) return *existing->second;
        auto chunk = pool_.acquire();
        chunk->resetIncarnation(index);
        auto record = std::make_unique<Record>(std::move(chunk), static_cast<std::size_t>(levelCount_));
        auto* pointer = record.get();
        records_.emplace(index, std::move(record));
        try {
            chunks_.set(index, pointer);
        } catch (...) {
            auto owned = std::move(records_.find(index)->second->chunk);
            records_.erase(index);
            owned->resetIncarnation(index);
            pool_.release(std::move(owned));
            throw;
        }
        return *pointer;
    }

    void reconcileUsers(const DesiredMap& desired) {
        for (const auto& [index, level] : desired) (void)level, ensureRecord(index);
        for (const auto& [index, oldLevel] : requested_) {
            const auto next = desired.find(index);
            if (next == desired.end() || next->second != oldLevel)
                --records_.at(index)->users[static_cast<std::size_t>(oldLevel)];
        }
        for (const auto& [index, newLevel] : desired) {
            const auto old = requested_.find(index);
            if (old == requested_.end() || old->second != newLevel)
                ++records_.at(index)->users[static_cast<std::size_t>(newLevel)];
        }
    }

    [[nodiscard]] int targetLevel(const Record& record) const noexcept {
        for (int level = levelCount_ - 1; level >= 0; --level)
            if (record.users[static_cast<std::size_t>(level)] != 0) return level;
        return -1;
    }

    [[nodiscard]] common::GridBounds chunkWorldBounds(common::Point index) const noexcept {
        const common::Point min{
            common::Point::wrappedMultiply(index.x, chunkSize_.x),
            common::Point::wrappedMultiply(index.y, chunkSize_.y)};
        return {min, min + chunkSize_};
    }

    [[nodiscard]] bool dependenciesReady(common::Point index, int ownLevel) const {
        const auto bounds = chunkWorldBounds(index);
        for (const auto& dependency : dependencies_[static_cast<std::size_t>(ownLevel)]) {
            const auto layer = dependency.layer.lock();
            if (!layer || !layer->isReady(dependency.specification.requiredBounds(bounds),
                                          dependency.specification.level())) return false;
        }
        return true;
    }

    void reconcileLevels() {
        std::vector<common::Point> recycleIndices;
        for (auto& [index, record] : records_) {
            const int target = targetLevel(*record);
            while (record->level > target) {
                record->chunk->create(record->level, true);
                --record->level;
            }
            while (record->level < target) {
                const int next = record->level + 1;
                if (!dependenciesReady(index, next)) break;
                record->chunk->create(next, false);
                record->level = next;
            }
            if (target < 0 && record->level < 0) recycleIndices.push_back(index);
        }
        for (const auto index : recycleIndices) recycle(index);
    }

    void recycle(common::Point index) noexcept {
        const auto found = records_.find(index);
        if (found == records_.end()) return;
        (void)chunks_.erase(index);
        auto chunk = std::move(found->second->chunk);
        records_.erase(found);
        chunk->resetIncarnation(index);
        try { pool_.release(std::move(chunk)); } catch (...) {}
    }

    common::Point chunkSize_{};
    int levelCount_{};
    RollingGrid<Record*> chunks_;
    ObjectPool<ChunkT> pool_;
    std::vector<std::vector<Dependency>> dependencies_;
    std::map<common::Point, std::unique_ptr<Record>> records_;
    DesiredMap requested_;
    std::optional<Request> pendingRequest_;
    bool shutdown_{};
};

}
