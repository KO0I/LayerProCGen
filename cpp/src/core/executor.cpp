// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#include <layerprocgen/core/executor.hpp>

#include <stdexcept>

namespace runevision::layerprocgen {
namespace {
thread_local const void* currentInlineControl{};
thread_local const void* currentManagedControl{};
}

struct InlineExecutor::Control {
    explicit Control(ExceptionSink sink) : exceptionSink(std::move(sink)) {}

    ExceptionSink exceptionSink;
    std::stop_source stopSource;
    std::mutex mutex;
    std::condition_variable idleCondition;
    std::mutex sinkMutex;
    std::size_t active{};
    bool accepting{true};
};

InlineExecutor::InlineExecutor(ExceptionSink exceptionSink)
    : control_(std::make_shared<Control>(std::move(exceptionSink))) {}

InlineExecutor::~InlineExecutor() { shutdown(ExecutorShutdownPolicy::drain); }

bool InlineExecutor::execute(Task task) {
    if (!task) {
        return false;
    }
    auto control = control_;
    {
        std::scoped_lock lock(control->mutex);
        if (!control->accepting) {
            return false;
        }
        ++control->active;
    }

    const auto* previousControl = currentInlineControl;
    currentInlineControl = control.get();
    try {
        task(control->stopSource.get_token());
    } catch (...) {
        reportException(control, std::current_exception());
    }
    currentInlineControl = previousControl;

    {
        std::scoped_lock lock(control->mutex);
        --control->active;
    }
    control->idleCondition.notify_all();
    return true;
}

void InlineExecutor::requestStop() noexcept {
    auto control = control_;
    {
        std::scoped_lock lock(control->mutex);
        control->accepting = false;
    }
    control->stopSource.request_stop();
}

void InlineExecutor::shutdown(ExecutorShutdownPolicy policy) noexcept {
    auto control = control_;
    {
        std::scoped_lock lock(control->mutex);
        control->accepting = false;
    }
    if (policy == ExecutorShutdownPolicy::cancelPending) {
        control->stopSource.request_stop();
    }
    if (currentInlineControl == control.get()) {
        return;
    }
    std::unique_lock lock(control->mutex);
    control->idleCondition.wait(lock, [&control] { return control->active == 0; });
}

void InlineExecutor::reportException(const std::shared_ptr<Control>& control,
                                     std::exception_ptr error) noexcept {
    if (!control->exceptionSink) {
        return;
    }
    try {
        std::scoped_lock lock(control->sinkMutex);
        control->exceptionSink(std::move(error));
    } catch (...) {
        // An exception reporter must never allow a callback failure to escape execute().
    }
}

struct ManagedExecutor::Control {
    explicit Control(ExceptionSink sink) : exceptionSink(std::move(sink)) {}

    ExceptionSink exceptionSink;
    std::stop_source stopSource;
    mutable std::mutex mutex;
    std::condition_variable_any workCondition;
    std::queue<Task> tasks;
    bool accepting{true};
    bool cancelPending{};
    std::mutex sinkMutex;
};

ManagedExecutor::ManagedExecutor(std::size_t workerCount, ExceptionSink exceptionSink)
    : control_(std::make_shared<Control>(std::move(exceptionSink))), workerCount_(workerCount) {
    if (workerCount == 0) {
        throw std::invalid_argument("ManagedExecutor requires at least one worker");
    }
    workers_.reserve(workerCount);
    try {
        for (std::size_t index = 0; index < workerCount; ++index) {
            workers_.emplace_back([control = control_] { workerLoop(std::move(control)); });
        }
    } catch (...) {
        close(control_, ExecutorShutdownPolicy::cancelPending);
        for (auto& worker : workers_) {
            if (worker.joinable()) {
                worker.join();
            }
        }
        throw;
    }
}

ManagedExecutor::~ManagedExecutor() {
    if (currentManagedControl == control_.get()) {
        close(control_, ExecutorShutdownPolicy::drain);
        retireWorkersFromCallback();
        return;
    }
    shutdown(ExecutorShutdownPolicy::drain);
}

bool ManagedExecutor::execute(Task task) {
    if (!task) {
        return false;
    }
    {
        std::scoped_lock lock(control_->mutex);
        if (!control_->accepting) {
            return false;
        }
        control_->tasks.push(std::move(task));
    }
    control_->workCondition.notify_one();
    return true;
}

void ManagedExecutor::requestStop() noexcept {
    close(control_, ExecutorShutdownPolicy::cancelPending);
}

void ManagedExecutor::shutdown(ExecutorShutdownPolicy policy) noexcept {
    if (currentManagedControl == control_.get()) {
        close(control_, policy);
        return;
    }

    std::scoped_lock shutdownLock(shutdownMutex_);
    close(control_, policy);
    for (auto& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

std::size_t ManagedExecutor::pending() const {
    std::scoped_lock lock(control_->mutex);
    return control_->tasks.size();
}

void ManagedExecutor::workerLoop(std::shared_ptr<Control> control) noexcept {
    const auto* previousControl = currentManagedControl;
    currentManagedControl = control.get();
    const auto token = control->stopSource.get_token();
    for (;;) {
        Task task;
        {
            std::unique_lock lock(control->mutex);
            control->workCondition.wait(lock, token, [&control] {
                return !control->tasks.empty() || !control->accepting;
            });
            if (control->cancelPending ||
                (control->tasks.empty() && !control->accepting) || token.stop_requested()) {
                break;
            }
            if (control->tasks.empty()) {
                continue;
            }
            task = std::move(control->tasks.front());
            control->tasks.pop();
        }

        try {
            task(token);
        } catch (...) {
            reportException(control, std::current_exception());
        }
    }
    currentManagedControl = previousControl;
}

void ManagedExecutor::reportException(const std::shared_ptr<Control>& control,
                                      std::exception_ptr error) noexcept {
    if (!control->exceptionSink) {
        return;
    }
    try {
        std::scoped_lock lock(control->sinkMutex);
        control->exceptionSink(std::move(error));
    } catch (...) {
        // Keep worker threads alive even if the injected reporter itself fails.
    }
}

void ManagedExecutor::close(const std::shared_ptr<Control>& control,
                            ExecutorShutdownPolicy policy) noexcept {
    std::queue<Task> cancelledTasks;
    {
        std::scoped_lock lock(control->mutex);
        control->accepting = false;
        if (policy == ExecutorShutdownPolicy::cancelPending) {
            control->cancelPending = true;
            control->tasks.swap(cancelledTasks);
        }
    }
    if (policy == ExecutorShutdownPolicy::cancelPending) {
        control->stopSource.request_stop();
    }
    control->workCondition.notify_all();
}

void ManagedExecutor::retireWorkersFromCallback() noexcept {
    std::shared_ptr<std::vector<std::thread>> workers;
    try {
        workers = std::make_shared<std::vector<std::thread>>();
    } catch (...) {
        for (auto& worker : workers_) {
            if (worker.joinable()) {
                worker.detach();
            }
        }
        return;
    }

    {
        std::scoped_lock shutdownLock(shutdownMutex_);
        workers->swap(workers_);
    }

    try {
        std::thread reaper([workers] {
            for (auto& worker : *workers) {
                if (worker.joinable()) {
                    worker.join();
                }
            }
        });
        reaper.detach();
    } catch (...) {
        // Resource exhaustion must not turn callback-initiated destruction into termination.
        for (auto& worker : *workers) {
            if (worker.joinable()) {
                worker.detach();
            }
        }
    }
}

}
