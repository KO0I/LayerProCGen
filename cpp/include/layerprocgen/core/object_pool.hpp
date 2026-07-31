// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <vector>

namespace runevision::layerprocgen {
template<class T>
class ObjectPool {
public:
    [[nodiscard]] std::unique_ptr<T> acquire() {
        std::scoped_lock lock(mutex_);
        if (inactive_.empty()) {
            ++total_;
            return std::make_unique<T>();
        }
        auto object = std::move(inactive_.back());
        inactive_.pop_back();
        return object;
    }

    void release(std::unique_ptr<T> object) {
        if (!object) throw std::invalid_argument("cannot release a null pooled object");
        object->reset();
        std::scoped_lock lock(mutex_);
        inactive_.push_back(std::move(object));
    }

    [[nodiscard]] std::size_t totalCount() const { std::scoped_lock lock(mutex_); return total_; }
    [[nodiscard]] std::size_t inactiveCount() const { std::scoped_lock lock(mutex_); return inactive_.size(); }
    [[nodiscard]] std::size_t activeCount() const { std::scoped_lock lock(mutex_); return total_ - inactive_.size(); }

private:
    mutable std::mutex mutex_;
    std::vector<std::unique_ptr<T>> inactive_;
    std::size_t total_{};
};
}
