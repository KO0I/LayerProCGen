// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <bit>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>

namespace runevision::common {
class RandomHash {
public:
    explicit constexpr RandomHash(std::uint32_t seed) noexcept : seed_(seed) {}
    explicit constexpr RandomHash(std::int32_t seed) noexcept : seed_(static_cast<std::uint32_t>(seed)) {}
    [[nodiscard]] constexpr std::uint32_t hash(std::uint32_t value) const noexcept { return finish(round(seed_ + prime5 + 4U, value)); }
    [[nodiscard]] constexpr std::uint32_t hash(std::int32_t value) const noexcept { return hash(static_cast<std::uint32_t>(value)); }
    [[nodiscard]] constexpr std::uint32_t hash(std::initializer_list<std::uint32_t> values) const noexcept {
        std::uint32_t accumulator = seed_ + prime5 + static_cast<std::uint32_t>(values.size() * 4U);
        for (const auto value : values) accumulator = round(accumulator, value);
        return finish(accumulator);
    }
    [[nodiscard]] std::int32_t range(std::int32_t minimum, std::int32_t maximum, std::uint32_t value) const {
        if (maximum <= minimum) throw std::invalid_argument("maximum must exceed minimum");
        return minimum + static_cast<std::int32_t>(hash(value) % static_cast<std::uint32_t>(maximum - minimum));
    }
private:
    static constexpr std::uint32_t prime1 = 2654435761U, prime2 = 2246822519U, prime3 = 3266489917U, prime4 = 668265263U, prime5 = 374761393U;
    static constexpr std::uint32_t round(std::uint32_t value, std::uint32_t input) noexcept { return std::rotl(value + input * prime3, 17) * prime4; }
    static constexpr std::uint32_t finish(std::uint32_t value) noexcept { value ^= value >> 15U; value *= prime2; value ^= value >> 13U; value *= prime3; value ^= value >> 16U; return value; }
    std::uint32_t seed_{};
};
}
