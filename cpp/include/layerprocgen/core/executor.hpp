// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <queue>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

namespace runevision::layerprocgen {

/// Controls what happens to work that has not started when an executor shuts down.
enum class ExecutorShutdownPolicy {
    /// Reject new work and finish every task that was already accepted.
    drain,
    /// Reject new work, discard queued tasks, and request cooperative stop of running tasks.
    cancelPending,
};

class IExecutor {
public:
    using Task = std::function<void(std::stop_token)>;
    using ExceptionSink = std::function<void(std::exception_ptr)>;

    virtual ~IExecutor() = default;
    IExecutor(const IExecutor&) = delete;
    IExecutor& operator=(const IExecutor&) = delete;

    /// Accepts a task, or returns false after shutdown/stop has begun.
    virtual bool execute(Task task) = 0;
    /// Non-blocking cooperative cancellation. Queued work is discarded; this permanently
    /// supersedes a later drain request.
    virtual void requestStop() noexcept = 0;
    /// Closes submissions and blocks until all worker callbacks have returned. When called from
    /// one of this executor's callbacks, it closes immediately and that callback is joined by a
    /// later external shutdown or by destruction.
    virtual void shutdown(ExecutorShutdownPolicy policy) noexcept = 0;

protected:
    IExecutor() = default;
};

/// Executor for deterministic/single-threaded operation and tests.
class InlineExecutor final : public IExecutor {
public:
    explicit InlineExecutor(ExceptionSink exceptionSink = {});
    ~InlineExecutor() override;

    bool execute(Task task) override;
    void requestStop() noexcept override;
    void shutdown(ExecutorShutdownPolicy policy) noexcept override;

private:
    void reportException(std::exception_ptr error) noexcept;

    ExceptionSink exceptionSink_;
    std::stop_source stopSource_;
    std::mutex mutex_;
    std::condition_variable idleCondition_;
    std::mutex sinkMutex_;
    std::size_t active_{};
    bool accepting_{true};
};

/// Fixed-size FIFO executor owning all of its std::jthread workers.
class ManagedExecutor final : public IExecutor {
public:
    explicit ManagedExecutor(std::size_t workerCount, ExceptionSink exceptionSink = {});
    ~ManagedExecutor() override;

    bool execute(Task task) override;
    void requestStop() noexcept override;
    void shutdown(ExecutorShutdownPolicy policy) noexcept override;

    [[nodiscard]] std::size_t workerCount() const noexcept { return workers_.size(); }
    [[nodiscard]] std::size_t pending() const;

private:
    void workerLoop(std::stop_token token) noexcept;
    void reportException(std::exception_ptr error) noexcept;
    void close(ExecutorShutdownPolicy policy) noexcept;

    ExceptionSink exceptionSink_;
    mutable std::mutex mutex_;
    std::condition_variable_any workCondition_;
    std::queue<Task> tasks_;
    bool accepting_{true};
    bool cancelPending_{};
    std::vector<std::jthread> workers_;
    std::mutex shutdownMutex_;
    std::mutex sinkMutex_;
};

/// Wraps a callback so a pooled object's stale incarnation cannot be mutated.
/// The returned function reports whether the callback was accepted as current.
template <typename Incarnated, typename Callback>
auto guardIncarnation(Incarnated& object, std::uint64_t incarnation, Callback&& callback) {
    return [&object, incarnation, callback = std::forward<Callback>(callback)]() mutable -> bool {
        return object.invokeIfCurrent(incarnation, callback);
    };
}

}
