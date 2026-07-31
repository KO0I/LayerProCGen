// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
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

namespace detail {
template<class ChunkT>
struct ChunkHandleControl {
    ChunkT* chunk{};
    std::uint64_t incarnation{};
};
}

template<class ChunkT>
class ChunkHandle {
public:
    ChunkHandle() = default;
    explicit operator bool() const noexcept { return get() != nullptr; }
    [[nodiscard]] ChunkT* get() const noexcept {
        const auto control = control_.lock();
        return control && control->chunk && control->incarnation == incarnation_
            ? control->chunk : nullptr;
    }
    [[nodiscard]] ChunkT& operator*() const { return *checked(); }
    [[nodiscard]] ChunkT* operator->() const { return checked(); }
    [[nodiscard]] std::uint64_t incarnation() const noexcept { return incarnation_; }

private:
    template<class> friend class ChunkBasedDataLayer;
    ChunkHandle(const std::shared_ptr<detail::ChunkHandleControl<ChunkT>>& control,
                std::uint64_t incarnation) noexcept
        : control_(control), incarnation_(incarnation) {}
    [[nodiscard]] ChunkT* checked() const {
        if (auto* chunk = get()) return chunk;
        throw std::logic_error("stale chunk handle");
    }
    std::weak_ptr<detail::ChunkHandleControl<ChunkT>> control_;
    std::uint64_t incarnation_{};
};

// Deterministic and synchronous. Every request is an independently releasable
// retained acquisition; no executor or worker thread is involved.
template<class ChunkT>
class ChunkBasedDataLayer : public AbstractDataLayer {
    static_assert(std::is_base_of_v<LayerChunk, ChunkT>);

public:
    class ShutdownGuard {
    public:
        ShutdownGuard() = default;
        ShutdownGuard(const ShutdownGuard&) = delete;
        ShutdownGuard& operator=(const ShutdownGuard&) = delete;
        ShutdownGuard(ShutdownGuard&& other) noexcept : owner_(std::exchange(other.owner_, nullptr)) {}
        ShutdownGuard& operator=(ShutdownGuard&& other) noexcept {
            if (this != &other) {
                if (owner_) owner_->shutdown();
                owner_ = std::exchange(other.owner_, nullptr);
            }
            return *this;
        }
        ~ShutdownGuard() { if (owner_) owner_->shutdown(); }
    private:
        friend class ChunkBasedDataLayer;
        explicit ShutdownGuard(ChunkBasedDataLayer& owner) noexcept : owner_(&owner) {}
        ChunkBasedDataLayer* owner_{};
    };

    ChunkBasedDataLayer(common::Point chunkSize, int levelCount,
                        std::int32_t rollingGridWidth = 32,
                        std::int32_t rollingGridHeight = 0,
                        std::size_t rollingGridMaxOverlap = 3,
                        std::size_t maxUsers = std::numeric_limits<std::size_t>::max())
        : chunkSize_(chunkSize), levelCount_(levelCount),
          chunks_(rollingGridWidth,
                  rollingGridHeight == 0 ? rollingGridWidth : rollingGridHeight,
                  rollingGridMaxOverlap),
          dependencies_(checkedLevelCount(levelCount)), maxUsers_(maxUsers),
          requestControl_(std::make_shared<detail::LayerRequestControl>()) {
        if (chunkSize.x <= 0 || chunkSize.y <= 0)
            throw std::invalid_argument("chunk size must be positive");
        if (maxUsers == 0) throw std::invalid_argument("maximum users must be positive");
        requestControl_->release = [this](std::uint64_t id) { releaseRequest(id); };
    }

    // This fallback only invalidates controls and destroys storage. Concrete
    // layers must call shutdown() while their derived members are alive, either
    // explicitly or with a ShutdownGuard declared after those members.
    ~ChunkBasedDataLayer() override { abandonWithoutCallbacks(); }
    ChunkBasedDataLayer(const ChunkBasedDataLayer&) = delete;
    ChunkBasedDataLayer& operator=(const ChunkBasedDataLayer&) = delete;

    [[nodiscard]] ShutdownGuard makeShutdownGuard() noexcept { return ShutdownGuard(*this); }

    [[nodiscard]] common::Point worldToChunk(common::Point world) const noexcept {
        return {common::floor_div(world.x, chunkSize_.x),
                common::floor_div(world.y, chunkSize_.y)};
    }

    [[nodiscard]] LayerRequest request(const common::GridBounds& bounds, int level) override {
        OperationScope operation(*this);
        validateLevel(level);
        if (shutdown_ || shuttingDown_ || shutdownRequested_)
            throw std::logic_error("layer is shut down");
        const auto indices = indicesIn(bounds);
        if (nextRequestId_ == std::numeric_limits<std::uint64_t>::max())
            throw std::overflow_error("layer request id overflow");
        const auto id = nextRequestId_ + 1;
        auto [entry, inserted] = requests_.try_emplace(id);
        if (!inserted) throw std::logic_error("duplicate layer request id");
        // Publish the ID reservation before recursive same-layer requests. A
        // failed request may leave an harmless gap, but can never alias a token.
        nextRequestId_ = id;
        try {
            entry->second.usages.reserve(indices.size());
            for (const auto index : indices) {
                // Record the rollback entry before mutating counts. If vector
                // growth throws, no acquisition has happened yet.
                entry->second.usages.push_back({index, level});
                acquireUsage(index, level);
            }
            nextRequestId_ = id;
            return {requestControl_, id};
        } catch (...) {
            auto usages = std::move(entry->second.usages);
            requests_.erase(entry);
            // The final entry denotes a failed acquire and was never counted.
            if (!usages.empty()) usages.pop_back();
            releaseUsages(usages);
            throw;
        }
    }

    // Compatibility adapter for the original single pending-root API.
    void setRequiredBounds(common::GridBounds bounds, int level) {
        validateLevel(level);
        pendingRequest_ = PendingRequest{bounds, level};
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
        if (pendingRequest_) {
            auto replacement = request(pendingRequest_->bounds, pendingRequest_->level);
            legacyRequest_ = std::move(replacement); // acquire new before releasing old
        } else {
            legacyRequest_.release();
        }
    }

    [[nodiscard]] ChunkHandle<ChunkT> tryGetChunk(common::Point index,
                                                   int minimumLevel = 0) const {
        validateLevel(minimumLevel);
        const auto record = chunks_.get(index);
        if (!record || (*record)->level < minimumLevel) return {};
        return {(*record)->handle, (*record)->handle->incarnation};
    }

    [[nodiscard]] bool isReady(const common::GridBounds& worldBounds,
                               int level) const override {
        validateLevel(level);
        for (const auto index : indicesIn(worldBounds)) {
            const auto record = chunks_.get(index);
            if (!record || (*record)->level < level) return false;
        }
        return true;
    }

    [[nodiscard]] int currentLevel(common::Point index) const noexcept {
        const auto record = chunks_.get(index);
        return record ? (*record)->level : -1;
    }

    [[nodiscard]] std::size_t userCount(common::Point index, int level) const {
        validateLevel(level);
        const auto found = records_.find(index);
        return found == records_.end() ? 0
            : found->second->users[static_cast<std::size_t>(level)];
    }

    [[nodiscard]] std::size_t activeChunkCount() const noexcept { return records_.size(); }
    [[nodiscard]] std::size_t pooledChunkCount() const { return pool_.inactiveCount(); }

    void shutdown() noexcept override {
        if (shutdown_ || shuttingDown_) return;
        if (operationDepth_ != 0) {
            shutdownRequested_ = true;
            return;
        }
        performShutdown();
    }

protected:
    // Called whenever a pooled chunk starts a new incarnation. Derived layers
    // can bind per-layer services without requiring global sample singletons.
    virtual void prepareChunk(ChunkT&) noexcept {}

private:
    class OperationScope {
    public:
        explicit OperationScope(ChunkBasedDataLayer& owner) noexcept : owner_(owner) {
            ++owner_.operationDepth_;
        }
        OperationScope(const OperationScope&) = delete;
        OperationScope& operator=(const OperationScope&) = delete;
        ~OperationScope() {
            --owner_.operationDepth_;
            if (owner_.operationDepth_ == 0 && owner_.shutdownRequested_ &&
                !owner_.shutdown_ && !owner_.shuttingDown_)
                owner_.performShutdown();
        }
    private:
        ChunkBasedDataLayer& owner_;
    };

    void performShutdown() noexcept {
        shutdownRequested_ = false;
        shuttingDown_ = true;
        pendingRequest_.reset();
        legacyRequest_.release();
        while (!requests_.empty()) releaseRequest(requests_.begin()->first);
        // Defensive cleanup if a user callback previously threw. Visibility is
        // lowered before each destroy and providers remain retained until after it.
        while (!records_.empty()) {
            const auto index = records_.begin()->first;
            auto& record = *records_.begin()->second;
            for (auto& count : record.users) count = 0;
            lowerToTarget(record);
            if (records_.contains(index)) recycle(index);
        }
        requestControl_->active = false;
        requestControl_->release = {};
        shuttingDown_ = false;
        shutdown_ = true;
    }
    struct Dependency {
        std::weak_ptr<AbstractDataLayer> layer;
        LayerDependency specification;
    };
    struct Record {
        explicit Record(std::unique_ptr<ChunkT> value, std::size_t levels)
            : chunk(std::move(value)), users(levels), providers(levels),
              handle(std::make_shared<detail::ChunkHandleControl<ChunkT>>()) {}
        std::unique_ptr<ChunkT> chunk;
        std::vector<std::size_t> users;
        std::vector<std::vector<LayerRequest>> providers;
        std::shared_ptr<detail::ChunkHandleControl<ChunkT>> handle;
        common::Point index{};
        int level{-1};
        std::size_t teardownDepth{};
    };
    struct Usage { common::Point index; int level; };
    struct RequestRecord { std::vector<Usage> usages; };
    struct PendingRequest { common::GridBounds bounds; int level; };

    static std::size_t checkedLevelCount(int levelCount) {
        if (levelCount <= 0) throw std::invalid_argument("level count must be positive");
        return static_cast<std::size_t>(levelCount);
    }
    void validateLevel(int level) const {
        if (level < 0 || level >= levelCount_)
            throw std::out_of_range("chunk level is out of range");
    }

    [[nodiscard]] std::vector<common::Point> indicesIn(const common::GridBounds& bounds) const {
        const auto divided = bounds.divided(chunkSize_);
        std::vector<common::Point> result;
        for (std::int32_t x = divided.min.x; x < divided.max.x; ++x)
            for (std::int32_t y = divided.min.y; y < divided.max.y; ++y)
                result.push_back({x, y});
        return result;
    }

    Record& ensureRecord(common::Point index) {
        if (const auto found = records_.find(index); found != records_.end()) return *found->second;
        auto chunk = pool_.acquire();
        chunk->resetIncarnation(index);
        prepareChunk(*chunk);
        auto record = std::make_unique<Record>(std::move(chunk), static_cast<std::size_t>(levelCount_));
        record->index = index;
        record->handle->chunk = record->chunk.get();
        record->handle->incarnation = record->chunk->incarnation();
        auto* pointer = record.get();
        records_.emplace(index, std::move(record));
        try {
            chunks_.set(index, pointer);
        } catch (...) {
            invalidateAndPool(index);
            throw;
        }
        return *pointer;
    }

    [[nodiscard]] common::GridBounds chunkWorldBounds(common::Point index) const noexcept {
        const common::Point min{common::Point::wrappedMultiply(index.x, chunkSize_.x),
                                common::Point::wrappedMultiply(index.y, chunkSize_.y)};
        return {min, min + chunkSize_};
    }

    void ensureLevel(Record& record, int requestedLevel) {
        while (record.level < requestedLevel) {
            const int next = record.level + 1;
            std::vector<LayerRequest> retained;
            try {
                if (next > 0) {
                    const auto ownBounds = chunkWorldBounds(record.index);
                    retained.push_back(request({ownBounds.min - common::Point{1, 1},
                                                ownBounds.max + common::Point{1, 1}}, next - 1));
                }
                for (const auto& dependency : dependencies_[static_cast<std::size_t>(next)]) {
                    const auto provider = dependency.layer.lock();
                    if (!provider) throw std::runtime_error("dependency layer expired");
                    retained.push_back(provider->request(
                        dependency.specification.requiredBounds(chunkWorldBounds(record.index)),
                        dependency.specification.level()));
                }
                record.chunk->create(next, false);
                // Level zero may have been hidden by an outer destroy callback
                // before this reentrant acquisition recreated the same record.
                if (next == 0) chunks_.set(record.index, &record);
                // C# publishes both visibility and retained provider data only
                // after Create returns successfully.
                record.providers[static_cast<std::size_t>(next)] = std::move(retained);
                record.level = next;
            } catch (...) {
                // Releasing the same-layer lower-level acquisition must not
                // recursively recycle this record while this frame uses it.
                ++record.teardownDepth;
                retained.clear();
                --record.teardownDepth;
                lowerToTarget(record);
                throw;
            }
        }
    }

    void acquireUsage(common::Point index, int level) {
        Record& record = ensureRecord(index);
        auto& count = record.users[static_cast<std::size_t>(level)];
        if (count == maxUsers_) {
            if (targetLevel(record) < 0 && record.level < 0) recycle(index);
            throw std::overflow_error("chunk user count overflow");
        }
        ensureLevel(record, level);
        ++count;
    }

    [[nodiscard]] int targetLevel(const Record& record) const noexcept {
        for (int level = levelCount_ - 1; level >= 0; --level)
            if (record.users[static_cast<std::size_t>(level)] != 0) return level;
        return -1;
    }

    void releaseRequest(std::uint64_t id) noexcept {
        OperationScope operation(*this);
        const auto found = requests_.find(id);
        if (found == requests_.end()) return;
        auto usages = std::move(found->second.usages);
        requests_.erase(found);
        releaseUsages(usages);
    }

    void releaseUsages(std::vector<Usage>& usages) noexcept {
        for (auto it = usages.rbegin(); it != usages.rend(); ++it) releaseUsage(*it);
        usages.clear();
    }

    void releaseUsage(const Usage& usage) noexcept {
        const auto found = records_.find(usage.index);
        if (found == records_.end()) return;
        Record& record = *found->second;
        auto& count = record.users[static_cast<std::size_t>(usage.level)];
        if (count == 0) return; // guarded underflow; stale/double releases are harmless
        --count;
        if (record.teardownDepth != 0) return;
        lowerToTarget(record);
    }

    void lowerToTarget(Record& record) noexcept {
        const auto index = record.index;
        while (record.level > targetLevel(record)) {
            const int oldLevel = record.level;
            auto retained = std::move(record.providers[static_cast<std::size_t>(oldLevel)]);
            // Match C#: lower/remove public visibility before destroy callback.
            record.level = oldLevel - 1;
            if (oldLevel == 0) (void)chunks_.erase(index);
            ++record.teardownDepth;
            try { record.chunk->create(oldLevel, true); } catch (...) {}
            // Providers remain visible and counted throughout the callback.
            retained.clear();
            --record.teardownDepth;
            // The loop recomputes the target after every callback/provider
            // release, honoring reentrant ownership and level recreation.
        }
        if (targetLevel(record) < 0 && record.level < 0) recycle(index);
    }

    void recycle(common::Point index) noexcept {
        const auto found = records_.find(index);
        if (found == records_.end()) return;
        (void)chunks_.erase(index);
        found->second->handle->chunk = nullptr;
        auto chunk = std::move(found->second->chunk);
        records_.erase(found);
        chunk->resetIncarnation(index);
        try { pool_.release(std::move(chunk)); } catch (...) {}
    }

    void invalidateAndPool(common::Point index) noexcept {
        const auto found = records_.find(index);
        if (found == records_.end()) return;
        found->second->handle->chunk = nullptr;
        auto chunk = std::move(found->second->chunk);
        records_.erase(found);
        chunk->resetIncarnation(index);
        try { pool_.release(std::move(chunk)); } catch (...) {}
    }

    void abandonWithoutCallbacks() noexcept {
        if (!requestControl_) return;
        requestControl_->active = false;
        requestControl_->release = {};
        for (auto& [index, record] : records_) {
            (void)index;
            record->handle->chunk = nullptr;
        }
        requests_.clear();
        records_.clear(); // provider-token destructors may safely release other layers
        shutdown_ = true;
    }

    common::Point chunkSize_{};
    int levelCount_{};
    RollingGrid<Record*> chunks_;
    ObjectPool<ChunkT> pool_;
    std::vector<std::vector<Dependency>> dependencies_;
    std::map<common::Point, std::unique_ptr<Record>> records_;
    std::map<std::uint64_t, RequestRecord> requests_;
    std::size_t maxUsers_{};
    std::uint64_t nextRequestId_{};
    std::shared_ptr<detail::LayerRequestControl> requestControl_;
    std::optional<PendingRequest> pendingRequest_;
    LayerRequest legacyRequest_;
    bool shuttingDown_{};
    bool shutdownRequested_{};
    bool shutdown_{};
    std::size_t operationDepth_{};
};

}
