// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <layerprocgen/common/bounds.hpp>

namespace runevision::layerprocgen {
class AbstractDataLayer : public std::enable_shared_from_this<AbstractDataLayer> {
public:
    virtual ~AbstractDataLayer() = default;
    virtual void updateBounds() = 0;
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
