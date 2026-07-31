// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>
#include <layerprocgen/common/coordinate.hpp>
#include <layerprocgen/common/point.hpp>

namespace runevision::layerprocgen {
template<class T>
class RollingGrid {
public:
    RollingGrid(std::int32_t width, std::int32_t height, std::size_t maxOverlap = 3)
        : width_(width), height_(height), maxOverlap_(maxOverlap), cells_(checkedSize(width, height)) {
        if (maxOverlap == 0) throw std::invalid_argument("maxOverlap must be positive");
    }
    [[nodiscard]] std::optional<T> get(runevision::common::Point point) const {
        const auto& cell = cells_[slot(point)];
        for (const auto& entry : cell) if (entry.point == point) return entry.value;
        return std::nullopt;
    }
    void set(runevision::common::Point point, T value) {
        auto& cell = cells_[slot(point)];
        for (auto& entry : cell) if (entry.point == point) { entry.value = std::move(value); return; }
        if (cell.size() == maxOverlap_) throw std::overflow_error("RollingGrid maximum overlap exceeded");
        cell.push_back({point, std::move(value)});
        ++size_;
    }
    [[nodiscard]] bool erase(runevision::common::Point point) {
        auto& cell = cells_[slot(point)];
        for (auto it = cell.begin(); it != cell.end(); ++it) if (it->point == point) { cell.erase(it); --size_; return true; }
        return false;
    }
    [[nodiscard]] std::size_t size() const noexcept { return size_; }
private:
    struct Entry { runevision::common::Point point; T value; };
    static std::size_t checkedSize(std::int32_t width, std::int32_t height) {
        if (width <= 0 || height <= 0) throw std::invalid_argument("RollingGrid dimensions must be positive");
        return static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    }
    [[nodiscard]] std::size_t slot(runevision::common::Point point) const {
        return static_cast<std::size_t>(runevision::common::positive_mod(point.y, height_)) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(runevision::common::positive_mod(point.x, width_));
    }
    std::int32_t width_, height_;
    std::size_t maxOverlap_, size_{};
    std::vector<std::vector<Entry>> cells_;
};
}
