// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cmath>
#include <compare>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <layerprocgen/common/coordinate.hpp>

namespace runevision::common {
class Fixed8 {
public:
    static constexpr std::int32_t resolution = 256;
    static constexpr std::int32_t halfResolution = 128;
    static constexpr Fixed8 fromRaw(std::int32_t raw) noexcept { return Fixed8(raw, Raw{}); }
    explicit constexpr Fixed8(std::int32_t whole) noexcept : raw_(whole * resolution) {}
    explicit Fixed8(double value) : raw_(toRaw(value)) {}
    [[nodiscard]] constexpr std::int32_t raw() const noexcept { return raw_; }
    [[nodiscard]] constexpr std::int32_t floorToInt() const { return floor_div(raw_, resolution); }
    [[nodiscard]] constexpr std::int32_t ceilToInt() const { return ceil_div(raw_, resolution); }
    [[nodiscard]] constexpr std::int32_t roundToInt() const { return floor_div(raw_ + halfResolution, resolution); }
    [[nodiscard]] constexpr double toDouble() const noexcept { return static_cast<double>(raw_) / resolution; }
    constexpr auto operator<=>(const Fixed8&) const = default;
    constexpr Fixed8 operator-() const noexcept { return fromRaw(-raw_); }
    constexpr Fixed8& operator+=(Fixed8 other) noexcept { raw_ += other.raw_; return *this; }
    constexpr Fixed8& operator-=(Fixed8 other) noexcept { raw_ -= other.raw_; return *this; }
    friend constexpr Fixed8 operator+(Fixed8 a, Fixed8 b) noexcept { return a += b; }
    friend constexpr Fixed8 operator-(Fixed8 a, Fixed8 b) noexcept { return a -= b; }
    friend constexpr Fixed8 operator*(Fixed8 a, std::int32_t b) noexcept { return fromRaw(a.raw_ * b); }
    friend constexpr Fixed8 operator/(Fixed8 a, std::int32_t b) { return fromRaw(floor_div(a.raw_, b)); }
    friend constexpr Fixed8 operator*(Fixed8 a, Fixed8 b) noexcept { return fromRaw(static_cast<std::int32_t>((static_cast<std::int64_t>(a.raw_) * b.raw_) / resolution)); }
    friend constexpr Fixed8 operator/(Fixed8 a, Fixed8 b) { return fromRaw(static_cast<std::int32_t>(floor_div64(static_cast<std::int64_t>(a.raw_) * resolution, b.raw_))); }
    static constexpr Fixed8 lerp(Fixed8 a, Fixed8 b, Fixed8 t) noexcept { return fromRaw(a.raw_ + static_cast<std::int32_t>((static_cast<std::int64_t>(b.raw_ - a.raw_) * t.raw_) / resolution)); }
private:
    struct Raw {};
    constexpr Fixed8(std::int32_t raw, Raw) noexcept : raw_(raw) {}
    static std::int32_t toRaw(double value) {
        const auto scaled = std::floor(value * resolution);
        if (!std::isfinite(scaled) || scaled < std::numeric_limits<std::int32_t>::min() || scaled > std::numeric_limits<std::int32_t>::max()) throw std::overflow_error("Fixed8 value is out of range");
        return static_cast<std::int32_t>(scaled);
    }
    static constexpr std::int64_t floor_div64(std::int64_t value, std::int64_t divisor) {
        if (divisor == 0) throw std::invalid_argument("divisor must not be zero");
        const auto quotient = value / divisor;
        const auto remainder = value % divisor;
        return quotient - ((remainder != 0 && ((remainder < 0) != (divisor < 0))) ? 1 : 0);
    }
    std::int32_t raw_{};
};
}
