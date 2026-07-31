// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#include <layerprocgen/core/executor.hpp>

#include <stdexcept>

namespace runevision::layerprocgen {
namespace {
thread_local const InlineExecutor* currentInlineExecutor{};
}

InlineExecutor::InlineExecutor(ExceptionSink exceptionSink)
    : exceptionSink_(std::move(exceptionSink)) {}

InlineExecutor::~InlineExecutor() { shutdown(ExecutorShutdownPolicy::drain); }

bool InlineExecutor::execute(Task task) {
    if (!task) {
        return false;
    }
    {
        std::scoped_lock lock(mutex_);
        if (!accepting_) {
            return false;
        }
        ++active_;
    }

    const auto* previousExecutor = currentInlineExecutor;
    currentInlineExecutor = this;
    try {
        task(stopSource_.get_token());
    } catch (...) {
        reportException(std::current_exception());
    }
    currentInlineExecutor = previousExecutor;

    {
        std::scoped_lock lock(mutex_);
        --active_;
    }
    idleCondition_.notify_all();
    return true;
}

void InlineExecutor::requestStop() noexcept {
    {
        std::scoped_lock lock(mutex_);
        accepting_ = false;
    }
    stopSource_.request_stop();
}

void InlineExecutor::shutdown(ExecutorShutdownPolicy policy) noexcept {
    std::unique_lock lock(mutex_);
    accepting_ = false;
    if (policy == ExecutorShutdownPolicy::cancelPending) {
        stopSource_.request_stop();
    }
    if (currentInlineExecutor == this) {
        return;
    }
    idleCondition_.wait(lock, [this] { return active_ == 0; });
}

void InlineExecutor::reportException(std::exception_ptr error) noexcept {
    if (!exceptionSink_) {
        return;
    }
    try {
        std::scoped_lock lock(sinkMutex_);
        exceptionSink_(std::move(error));
    } catch (...) {
        // An exception reporter must never allow a callback failure to escape execute().
    }
}

ManagedExecutor::ManagedExecutor(std::size_t workerCount, ExceptionSink exceptionSink)
    : exceptionSink_(std::move(exceptionSink)) {
    if (workerCount == 0) {
        throw std::invalid_argument("ManagedExecutor requires at least one worker");
    }
    workers_.reserve(workerCount);
    for (std::size_t index = 0; index < workerCount; ++index) {
        workers_.emplace_back([this](std::stop_token token) { workerLoop(token); });
    }
}

ManagedExecutor::~ManagedExecutor() { shutdown(ExecutorShutdownPolicy::drain); }

bool ManagedExecutor::execute(Task task) {
    if (!task) {
        return false;
    }
    {
        std::scoped_lock lock(mutex_);
        if (!accepting_) {
            return false;
        }
        tasks_.push(std::move(task));
    }
    workCondition_.notify_one();
    return true;
}

void ManagedExecutor::requestStop() noexcept {
    close(ExecutorShutdownPolicy::cancelPending);
}

void ManagedExecutor::shutdown(ExecutorShutdownPolicy policy) noexcept {
    const auto caller = std::this_thread::get_id();
    for (const auto& worker : workers_) {
        if (worker.get_id() == caller) {
            close(policy);
            return;
        }
    }

    std::scoped_lock shutdownLock(shutdownMutex_);
    close(policy);
    for (auto& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

std::size_t ManagedExecutor::pending() const {
    std::scoped_lock lock(mutex_);
    return tasks_.size();
}

void ManagedExecutor::workerLoop(std::stop_token token) noexcept {
    for (;;) {
        Task task;
        {
            std::unique_lock lock(mutex_);
            workCondition_.wait(lock, token, [this] { return !tasks_.empty() || !accepting_; });
            if (cancelPending_ || (tasks_.empty() && !accepting_) || token.stop_requested()) {
                return;
            }
            if (tasks_.empty()) {
                continue;
            }
            task = std::move(tasks_.front());
            tasks_.pop();
        }

        try {
            task(token);
        } catch (...) {
            reportException(std::current_exception());
        }
    }
}

void ManagedExecutor::reportException(std::exception_ptr error) noexcept {
    if (!exceptionSink_) {
        return;
    }
    try {
        std::scoped_lock lock(sinkMutex_);
        exceptionSink_(std::move(error));
    } catch (...) {
        // Keep worker threads alive even if the injected reporter itself fails.
    }
}

void ManagedExecutor::close(ExecutorShutdownPolicy policy) noexcept {
    {
        std::scoped_lock lock(mutex_);
        accepting_ = false;
        if (policy == ExecutorShutdownPolicy::cancelPending) {
            cancelPending_ = true;
            std::queue<Task> empty;
            tasks_.swap(empty);
        }
    }
    if (policy == ExecutorShutdownPolicy::cancelPending) {
        for (auto& worker : workers_) {
            worker.request_stop();
        }
    }
    workCondition_.notify_all();
}

}
