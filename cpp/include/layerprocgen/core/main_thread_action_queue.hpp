// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <utility>

namespace runevision::layerprocgen {

class MainThreadActionQueue {
public:
    using Action = std::function<void()>;

    void enqueue(Action action) {
        std::scoped_lock lock(mutex_);
        regular_.push(std::move(action));
    }

    void enqueueFastTrack(Action action) {
        std::scoped_lock lock(mutex_);
        fastTrack_.push(std::move(action));
    }

    void enqueueNextFrame(Action action) {
        std::scoped_lock lock(mutex_);
        nextFrame_.push(std::move(action));
    }

    [[nodiscard]] std::size_t queueCount() const {
        std::scoped_lock lock(mutex_);
        return regular_.size() + fastTrack_.size() + nextFrame_.size();
    }

    [[nodiscard]] bool idle() const { return queueCount() == 0; }

    /// Processes the next-frame snapshot, then up to actionBudget fast-track or regular actions.
    ///
    /// The portable deterministic budget is an action count, not a time duration. A recursive or
    /// overlapping call returns zero while the active call continues processing without holding the
    /// queue mutex during callbacks.
    std::size_t process(std::size_t actionBudget) {
        std::size_t processed{};
        std::size_t nextFrameCount{};
        {
            std::scoped_lock lock(mutex_);
            if (processing_) {
                return 0;
            }
            processing_ = true;
            nextFrameCount = nextFrame_.size();
        }
        ProcessingGuard processingGuard(*this);
        while (nextFrameCount > 0) {
            Action action;
            {
                std::scoped_lock lock(mutex_);
                action = std::move(nextFrame_.front());
                nextFrame_.pop();
            }
            action();
            ++processed;
            --nextFrameCount;
        }

        std::size_t budgetedProcessed{};
        while (budgetedProcessed < actionBudget) {
            Action action;
            {
                std::scoped_lock lock(mutex_);
                if (fastTrack_.empty() && regular_.empty()) {
                    break;
                }
                auto& queue = fastTrack_.empty() ? regular_ : fastTrack_;
                action = std::move(queue.front());
                queue.pop();
            }
            action();
            ++processed;
            ++budgetedProcessed;
        }
        return processed;
    }

private:
    class ProcessingGuard {
    public:
        explicit ProcessingGuard(MainThreadActionQueue& owner) : owner_(owner) {}
        ProcessingGuard(const ProcessingGuard&) = delete;
        ProcessingGuard& operator=(const ProcessingGuard&) = delete;

        ~ProcessingGuard() {
            std::scoped_lock lock(owner_.mutex_);
            owner_.processing_ = false;
        }

    private:
        MainThreadActionQueue& owner_;
    };

    mutable std::mutex mutex_;
    bool processing_{};
    std::queue<Action> regular_;
    std::queue<Action> fastTrack_;
    std::queue<Action> nextFrame_;
};

}