// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <mutex>
#include <string>
#include <unordered_map>

namespace runevision::layerprocgen {
class WorkTracker {
public:
    void start() {
        std::scoped_lock lock(mutex_);
        estimated_.clear(); needed_.clear(); done_.clear(); tracking_ = true;
    }
    void stop() { std::scoped_lock lock(mutex_); tracking_ = false; }
    void addEstimated(const std::string& key, double work) { add(estimated_, key, work); }
    void addNeeded(const std::string& key, double work) { add(needed_, key, work); }
    void addDone(const std::string& key, double work) { add(done_, key, work); }
    void workIsKnown(const std::string& key) {
        std::scoped_lock lock(mutex_);
        if (tracking_) estimated_[key] = needed_[key];
    }
    [[nodiscard]] double progress() const {
        std::scoped_lock lock(mutex_);
        double totalNeeded{};
        double totalDone{};
        for (const auto& [key, estimate] : estimated_) {
            totalNeeded += std::max(estimate, value(needed_, key));
            totalDone += value(done_, key);
        }
        return totalNeeded == 0.0 ? 0.0 : totalDone / totalNeeded;
    }
private:
    using WorkMap = std::unordered_map<std::string, double>;
    static double value(const WorkMap& values, const std::string& key) { const auto it = values.find(key); return it == values.end() ? 0.0 : it->second; }
    void add(WorkMap& values, const std::string& key, double work) {
        std::scoped_lock lock(mutex_);
        if (tracking_) values[key] += work;
    }
    mutable std::mutex mutex_;
    bool tracking_{};
    WorkMap estimated_, needed_, done_;
};
}
