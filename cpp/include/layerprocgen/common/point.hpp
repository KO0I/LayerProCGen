// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <bit>
#include <cmath>
#include <compare>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace runevision::common {
struct Point {
    std::int32_t x{};
    std::int32_t y{};
    constexpr auto operator<=>(const Point&) const = default;
    [[nodiscard]] constexpr std::int32_t at(std::size_t index) const { if (index == 0) return x; if (index == 1) return y; throw std::out_of_range("Point index"); }
    [[nodiscard]] constexpr std::int64_t squaredMagnitude() const noexcept { return static_cast<std::int64_t>(x) * x + static_cast<std::int64_t>(y) * y; }
    [[nodiscard]] double magnitude() const { return std::sqrt(static_cast<double>(squaredMagnitude())); }
    [[nodiscard]] static constexpr std::int32_t wrappedAdd(std::int32_t a, std::int32_t b) noexcept {
        return std::bit_cast<std::int32_t>(std::bit_cast<std::uint32_t>(a) + std::bit_cast<std::uint32_t>(b));
    }
    [[nodiscard]] static constexpr std::int32_t wrappedSubtract(std::int32_t a, std::int32_t b) noexcept {
        return std::bit_cast<std::int32_t>(std::bit_cast<std::uint32_t>(a) - std::bit_cast<std::uint32_t>(b));
    }
    [[nodiscard]] static constexpr std::int32_t wrappedMultiply(std::int32_t a, std::int32_t b) noexcept {
        return std::bit_cast<std::int32_t>(std::bit_cast<std::uint32_t>(a) * std::bit_cast<std::uint32_t>(b));
    }
    [[nodiscard]] static constexpr std::int32_t wrappedNegate(std::int32_t value) noexcept {
        return wrappedSubtract(0, value);
    }
    [[nodiscard]] static constexpr Point rotate(Point point, std::int32_t quarters) noexcept {
        const auto q = ((quarters % 4) + 4) % 4;
        if (q == 1) return {wrappedNegate(point.y), point.x};
        if (q == 2) return {wrappedNegate(point.x), wrappedNegate(point.y)};
        if (q == 3) return {point.y, wrappedNegate(point.x)};
        return point;
    }
    friend constexpr Point operator+(Point a, Point b) noexcept { return {wrappedAdd(a.x, b.x), wrappedAdd(a.y, b.y)}; }
    friend constexpr Point operator-(Point a, Point b) noexcept { return {wrappedSubtract(a.x, b.x), wrappedSubtract(a.y, b.y)}; }
    friend constexpr Point operator*(Point a, std::int32_t factor) noexcept { return {wrappedMultiply(a.x, factor), wrappedMultiply(a.y, factor)}; }
    friend constexpr Point operator/(Point a, std::int32_t divisor) {
        if (divisor == 0) throw std::invalid_argument("Point divisor cannot be zero");
        if (divisor == -1 && (a.x == std::numeric_limits<std::int32_t>::min() || a.y == std::numeric_limits<std::int32_t>::min())) {
            throw std::overflow_error("Point division overflow");
        }
        return {a.x / divisor, a.y / divisor};
    }
};
struct Point3 {
    std::int32_t x{}; std::int32_t y{}; std::int32_t z{};
    constexpr auto operator<=>(const Point3&) const = default;
};
}
