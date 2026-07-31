// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cmath>
#include <compare>
#include <cstdint>
#include <stdexcept>

namespace runevision::common {
struct Point {
    std::int32_t x{};
    std::int32_t y{};
    constexpr auto operator<=>(const Point&) const = default;
    [[nodiscard]] constexpr std::int32_t at(std::size_t index) const { if (index == 0) return x; if (index == 1) return y; throw std::out_of_range("Point index"); }
    [[nodiscard]] constexpr std::int64_t squaredMagnitude() const noexcept { return static_cast<std::int64_t>(x) * x + static_cast<std::int64_t>(y) * y; }
    [[nodiscard]] double magnitude() const { return std::sqrt(static_cast<double>(squaredMagnitude())); }
    [[nodiscard]] static constexpr Point rotate(Point point, std::int32_t quarters) noexcept { const auto q = ((quarters % 4) + 4) % 4; if (q == 1) return {-point.y, point.x}; if (q == 2) return {-point.x, -point.y}; if (q == 3) return {point.y, -point.x}; return point; }
    friend constexpr Point operator+(Point a, Point b) noexcept { return {a.x + b.x, a.y + b.y}; }
    friend constexpr Point operator-(Point a, Point b) noexcept { return {a.x - b.x, a.y - b.y}; }
    friend constexpr Point operator*(Point a, std::int32_t factor) noexcept { return {a.x * factor, a.y * factor}; }
};
struct Point3 {
    std::int32_t x{}; std::int32_t y{}; std::int32_t z{};
    constexpr auto operator<=>(const Point3&) const = default;
};
}
