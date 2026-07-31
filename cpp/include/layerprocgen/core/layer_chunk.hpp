// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <layerprocgen/common/point.hpp>
#include <mutex>
#include <utility>

namespace runevision::layerprocgen {
class LayerChunk {
public:
    virtual ~LayerChunk() = default;
    virtual void create(int level, bool destroy) = 0;
    [[nodiscard]] common::Point index() const noexcept { std::scoped_lock lock(incarnationMutex_); return index_; }
    [[nodiscard]] std::uint64_t incarnation() const noexcept { std::scoped_lock lock(incarnationMutex_); return incarnation_; }
    [[nodiscard]] bool isCurrent(std::uint64_t token) const noexcept { std::scoped_lock lock(incarnationMutex_); return token == incarnation_; }
    void resetIncarnation(common::Point index) noexcept { std::scoped_lock lock(incarnationMutex_); index_ = index; ++incarnation_; if (incarnation_ == 0) ++incarnation_; }

    template <typename Callback>
    bool invokeIfCurrent(std::uint64_t token, Callback&& callback) {
        std::scoped_lock lock(incarnationMutex_);
        if (token != incarnation_) return false;
        std::invoke(std::forward<Callback>(callback));
        return true;
    }
private:
    mutable std::recursive_mutex incarnationMutex_;
    common::Point index_{};
    std::uint64_t incarnation_{1};
};
}
