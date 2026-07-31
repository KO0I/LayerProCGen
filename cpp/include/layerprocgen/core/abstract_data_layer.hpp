// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <layerprocgen/common/bounds.hpp>

namespace runevision::layerprocgen {
namespace detail {
struct LayerRequestControl {
    std::function<void(std::uint64_t)> release;
    bool active{true};
};
}

class LayerRequest {
public:
    LayerRequest() = default;
    LayerRequest(const LayerRequest&) = delete;
    LayerRequest& operator=(const LayerRequest&) = delete;
    LayerRequest(LayerRequest&& other) noexcept
        : control_(std::move(other.control_)), id_(std::exchange(other.id_, 0)) {}
    LayerRequest& operator=(LayerRequest&& other) noexcept {
        if (this != &other) {
            release();
            control_ = std::move(other.control_);
            id_ = std::exchange(other.id_, 0);
        }
        return *this;
    }
    ~LayerRequest() { release(); }

    void release() noexcept {
        if (id_ == 0) return;
        const auto id = std::exchange(id_, 0);
        if (const auto control = control_.lock(); control && control->active && control->release) {
            try { control->release(id); } catch (...) {}
        }
        control_.reset();
    }
    [[nodiscard]] explicit operator bool() const noexcept { return id_ != 0; }

private:
    template<class> friend class ChunkBasedDataLayer;
    LayerRequest(std::weak_ptr<detail::LayerRequestControl> control, std::uint64_t id) noexcept
        : control_(std::move(control)), id_(id) {}
    std::weak_ptr<detail::LayerRequestControl> control_;
    std::uint64_t id_{};
};

class AbstractDataLayer : public std::enable_shared_from_this<AbstractDataLayer> {
public:
    virtual ~AbstractDataLayer() = default;
    virtual void updateBounds() = 0;
    [[nodiscard]] virtual LayerRequest request(const common::GridBounds&, int) {
        throw std::logic_error("layer does not support retained requests");
    }
    [[nodiscard]] virtual bool isReady(const common::GridBounds&, int level) const = 0;
    virtual void shutdown() noexcept = 0;
};

class LayerRegistry {
public:
    void add(std::string name, std::shared_ptr<AbstractDataLayer> layer) {
        if (!layer) throw std::invalid_argument("layer cannot be null");
        if (!layers_.emplace(std::move(name), std::move(layer)).second) throw std::logic_error("duplicate layer name");
    }
    [[nodiscard]] std::shared_ptr<AbstractDataLayer> find(const std::string& name) const {
        const auto found = layers_.find(name); return found == layers_.end() ? nullptr : found->second;
    }
    void shutdown() noexcept { for (auto& [name, layer] : layers_) { (void)name; layer->shutdown(); } layers_.clear(); }
    ~LayerRegistry() { shutdown(); }
private:
    std::unordered_map<std::string, std::shared_ptr<AbstractDataLayer>> layers_;
};
}
