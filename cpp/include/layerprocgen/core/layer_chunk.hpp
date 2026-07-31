// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <layerprocgen/common/point.hpp>

namespace runevision::layerprocgen {
class LayerChunk {
public:
    virtual ~LayerChunk() = default;
    virtual void create(int level, bool destroy) = 0;
    [[nodiscard]] common::Point index() const noexcept { return index_; }
    [[nodiscard]] std::uint64_t incarnation() const noexcept { return incarnation_; }
    [[nodiscard]] bool isCurrent(std::uint64_t token) const noexcept { return token == incarnation_; }
    void resetIncarnation(common::Point index) noexcept { index_ = index; ++incarnation_; if (incarnation_ == 0) ++incarnation_; }
private:
    common::Point index_{};
    std::uint64_t incarnation_{1};
};
}
