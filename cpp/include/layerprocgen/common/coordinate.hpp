// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <stdexcept>

namespace runevision::common {
constexpr std::int32_t positive_mod(std::int32_t value, std::int32_t divisor) {
    if (divisor <= 0) throw std::invalid_argument("divisor must be positive");
    const auto remainder = value % divisor;
    return remainder < 0 ? remainder + divisor : remainder;
}
constexpr std::int32_t floor_div(std::int32_t value, std::int32_t divisor) {
    if (divisor <= 0) throw std::invalid_argument("divisor must be positive");
    const auto quotient = value / divisor;
    return quotient - (value % divisor < 0 ? 1 : 0);
}
constexpr std::int32_t ceil_div(std::int32_t value, std::int32_t divisor) {
    if (divisor <= 0) throw std::invalid_argument("divisor must be positive");
    const auto quotient = value / divisor;
    return quotient + (value % divisor > 0 ? 1 : 0);
}
}
