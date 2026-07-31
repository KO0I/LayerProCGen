// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <layerprocgen/common/coordinate.hpp>
#include <layerprocgen/common/point.hpp>

namespace runevision::common {
struct GridBounds {
    Point min{};
    Point max{};
    constexpr auto operator<=>(const GridBounds&) const = default;
    [[nodiscard]] constexpr bool empty() const noexcept { return max.x <= min.x || max.y <= min.y; }
    [[nodiscard]] constexpr Point size() const noexcept { return max - min; }
    [[nodiscard]] constexpr bool contains(Point point) const noexcept { return min.x <= point.x && min.y <= point.y && max.x > point.x && max.y > point.y; }
    [[nodiscard]] constexpr bool contains(GridBounds other) const noexcept { return min.x <= other.min.x && min.y <= other.min.y && max.x >= other.max.x && max.y >= other.max.y; }
    [[nodiscard]] constexpr bool overlaps(GridBounds other) const noexcept { return min.x <= other.max.x && min.y <= other.max.y && max.x >= other.min.x && max.y >= other.min.y; }
    [[nodiscard]] constexpr GridBounds divided(Point scale) const { return {{floor_div(min.x, scale.x), floor_div(min.y, scale.y)}, {ceil_div(max.x, scale.x), ceil_div(max.y, scale.y)}}; }
    [[nodiscard]] constexpr GridBounds intersection(GridBounds other) const noexcept { return {{std::max(min.x, other.min.x), std::max(min.y, other.min.y)}, {std::min(max.x, other.max.x), std::min(max.y, other.max.y)}}; }
};
}
