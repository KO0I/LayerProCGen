// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <stdexcept>
#include <layerprocgen/common/bounds.hpp>

namespace runevision::layerprocgen {
class LayerDependency {
public:
    LayerDependency(common::Point padding, int level) : padding_(padding), level_(level) {
        if (padding.x < 0 || padding.y < 0) throw std::invalid_argument("dependency padding cannot be negative");
        if (level < 0) throw std::invalid_argument("dependency level cannot be negative");
    }
    [[nodiscard]] constexpr int level() const noexcept { return level_; }
    [[nodiscard]] constexpr common::GridBounds requiredBounds(common::GridBounds bounds) const noexcept {
        return {bounds.min - padding_, bounds.max + padding_};
    }
private:
    common::Point padding_{};
    int level_{};
};

class TopLayerDependency {
public:
    TopLayerDependency(common::Point focus, common::Point size, int level) : focus_(focus), size_(size), level_(level) {
        if (size.x < 0 || size.y < 0 || level < 0) throw std::invalid_argument("invalid top-layer dependency");
    }
    void setFocus(common::Point focus) noexcept { focus_ = focus; }
    void setSize(common::Point size) { if (size.x < 0 || size.y < 0) throw std::invalid_argument("size cannot be negative"); size_ = size; }
    [[nodiscard]] constexpr common::GridBounds worldBounds() const noexcept { const auto min = focus_ - size_ / 2; return {min, min + size_}; }
    [[nodiscard]] common::GridBounds chunkBounds(common::Point chunkSize) const {
        if (chunkSize.x <= 0 || chunkSize.y <= 0) throw std::invalid_argument("chunk size must be positive");
        return worldBounds().divided(chunkSize);
    }
    [[nodiscard]] constexpr int level() const noexcept { return level_; }
private:
    common::Point focus_{};
    common::Point size_{};
    int level_{};
};
}
