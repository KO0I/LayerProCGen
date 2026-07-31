#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/core/executor.hpp>
#include <layerprocgen/core/layer_chunk.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using runevision::layerprocgen::ExecutorShutdownPolicy;
using runevision::layerprocgen::InlineExecutor;
using runevision::layerprocgen::LayerChunk;
using runevision::layerprocgen::ManagedExecutor;
using runevision::layerprocgen::guardIncarnation;

namespace {
class TestChunk final : public LayerChunk {
public:
    void create(int, bool) override {}
};
}

TEST_CASE("executor: inline tasks run immediately in submission order") {
    InlineExecutor executor;
    std::vector<int> order;
    bool stopped{};

    REQUIRE(executor.execute([&](std::stop_token token) {
        stopped = token.stop_requested();
        order.push_back(1);
    }));
    REQUIRE(executor.execute([&](std::stop_token) { order.push_back(2); }));

    REQUIRE(order == std::vector{1, 2});
    REQUIRE_FALSE(stopped);
}

TEST_CASE("executor: one managed worker runs tasks in FIFO order") {
    ManagedExecutor executor(1);
    std::mutex orderMutex;
    std::vector<int> order;

    for (int value = 0; value < 64; ++value) {
        REQUIRE(executor.execute([&, value](std::stop_token) {
            std::scoped_lock lock(orderMutex);
            order.push_back(value);
        }));
    }
    executor.shutdown(ExecutorShutdownPolicy::drain);

    REQUIRE(order.size() == 64);
    for (std::size_t index = 0; index < order.size(); ++index) {
        REQUIRE(order[index] == static_cast<int>(index));
    }
}

TEST_CASE("executor: stop request cancels running work and discards pending tasks") {
    ManagedExecutor executor(1);
    std::promise<void> runningPromise;
    auto running = runningPromise.get_future();
    std::atomic_bool observedStop{};
    std::atomic_bool pendingRan{};

    REQUIRE(executor.execute([&](std::stop_token token) {
        runningPromise.set_value();
        while (!token.stop_requested()) {
            std::this_thread::yield();
        }
        observedStop = token.stop_requested();
    }));
    running.wait();
    REQUIRE(executor.execute([&](std::stop_token) { pendingRan = true; }));

    executor.requestStop();
    executor.shutdown(ExecutorShutdownPolicy::cancelPending);

    REQUIRE(observedStop.load());
    REQUIRE_FALSE(pendingRan.load());
    REQUIRE_FALSE(executor.execute([](std::stop_token) {}));
}

TEST_CASE("executor: drain completes accepted tasks without requesting stop") {
    ManagedExecutor executor(3);
    std::atomic_size_t completed{};
    std::atomic_bool stopObserved{};

    for (std::size_t index = 0; index < 200; ++index) {
        REQUIRE(executor.execute([&](std::stop_token token) {
            stopObserved = stopObserved.load() || token.stop_requested();
            ++completed;
        }));
    }
    executor.shutdown(ExecutorShutdownPolicy::drain);

    REQUIRE(completed.load() == 200);
    REQUIRE_FALSE(stopObserved.load());
}

TEST_CASE("executor: callback exceptions are isolated through the injected sink") {
    std::mutex sinkMutex;
    std::vector<std::string> messages;
    std::atomic_size_t sinkCalls{};
    auto sink = [&](std::exception_ptr error) {
        ++sinkCalls;
        try {
            std::rethrow_exception(error);
        } catch (const std::exception& exception) {
            std::scoped_lock lock(sinkMutex);
            messages.emplace_back(exception.what());
        }
    };

    InlineExecutor inlineExecutor(sink);
    REQUIRE(inlineExecutor.execute([](std::stop_token) { throw std::runtime_error("inline"); }));

    ManagedExecutor managedExecutor(1, sink);
    REQUIRE(managedExecutor.execute([](std::stop_token) { throw std::runtime_error("managed"); }));
    REQUIRE(managedExecutor.execute([](std::stop_token) { throw 42; }));
    managedExecutor.shutdown(ExecutorShutdownPolicy::drain);

    REQUIRE(sinkCalls.load() == 3);
    REQUIRE(messages == std::vector<std::string>{"inline", "managed"});
}

TEST_CASE("executor: managed workers accept concurrent producers without losing work") {
    ManagedExecutor executor(4);
    constexpr std::size_t producerCount = 8;
    constexpr std::size_t tasksPerProducer = 250;
    std::atomic_size_t accepted{};
    std::atomic_size_t completed{};

    {
        std::vector<std::jthread> producers;
        producers.reserve(producerCount);
        for (std::size_t producer = 0; producer < producerCount; ++producer) {
            producers.emplace_back([&] {
                for (std::size_t task = 0; task < tasksPerProducer; ++task) {
                    if (executor.execute([&](std::stop_token) { ++completed; })) {
                        ++accepted;
                    }
                }
            });
        }
    }
    executor.shutdown(ExecutorShutdownPolicy::drain);

    REQUIRE(accepted.load() == producerCount * tasksPerProducer);
    REQUIRE(completed.load() == accepted.load());
}

TEST_CASE("executor: incarnation guard rejects stale pooled chunk callbacks") {
    TestChunk chunk;
    chunk.resetIncarnation({1, 2});
    const auto token = chunk.incarnation();
    int calls{};
    auto callback = guardIncarnation(chunk, token, [&] { ++calls; });

    REQUIRE(callback());
    chunk.resetIncarnation({3, 4});
    REQUIRE_FALSE(callback());
    REQUIRE(calls == 1);
}

TEST_CASE("executor: shutdown is safe when requested from a callback") {
    InlineExecutor inlineExecutor;
    REQUIRE(inlineExecutor.execute([&](std::stop_token) {
        inlineExecutor.shutdown(ExecutorShutdownPolicy::drain);
    }));

    ManagedExecutor managedExecutor(1);
    std::promise<void> callbackEnteredPromise;
    auto callbackEntered = callbackEnteredPromise.get_future();
    std::promise<void> releaseCallbackPromise;
    auto releaseCallback = releaseCallbackPromise.get_future().share();
    REQUIRE(managedExecutor.execute([&](std::stop_token) {
        callbackEnteredPromise.set_value();
        releaseCallback.wait();
        managedExecutor.shutdown(ExecutorShutdownPolicy::cancelPending);
    }));
    callbackEntered.wait();
    auto externalShutdown = std::async(std::launch::async, [&] {
        managedExecutor.shutdown(ExecutorShutdownPolicy::drain);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    releaseCallbackPromise.set_value();
    REQUIRE(externalShutdown.wait_for(std::chrono::seconds(1)) == std::future_status::ready);
}

TEST_CASE("executor: inline cancellation stop callback may reenter the executor") {
    InlineExecutor executor;
    bool callbackRan{};
    bool submissionAccepted{true};

    REQUIRE(executor.execute([&](std::stop_token token) {
        std::stop_callback callback(token, [&] {
            callbackRan = true;
            submissionAccepted = executor.execute([](std::stop_token) {});
        });
        executor.shutdown(ExecutorShutdownPolicy::cancelPending);
    }));

    REQUIRE(callbackRan);
    REQUIRE_FALSE(submissionAccepted);
}

TEST_CASE("executor: cancelling queued task destroys captures outside the queue lock") {
    ManagedExecutor executor(1);
    std::promise<void> workerEnteredPromise;
    auto workerEntered = workerEnteredPromise.get_future();
    std::promise<void> releaseWorkerPromise;
    auto releaseWorker = releaseWorkerPromise.get_future().share();
    std::promise<void> captureDestroyedPromise;
    auto captureDestroyed = captureDestroyedPromise.get_future();

    struct ReentrantCapture {
        ManagedExecutor* executor;
        std::promise<void>* destroyed;
        ~ReentrantCapture() {
            (void)executor->pending();
            destroyed->set_value();
        }
    };

    REQUIRE(executor.execute([&](std::stop_token) {
        workerEnteredPromise.set_value();
        releaseWorker.wait();
    }));
    workerEntered.wait();
    auto capture = std::make_shared<ReentrantCapture>();
    capture->executor = &executor;
    capture->destroyed = &captureDestroyedPromise;
    REQUIRE(executor.execute([capture](std::stop_token) {}));
    capture.reset();

    auto stop = std::async(std::launch::async, [&] { executor.requestStop(); });
    REQUIRE(stop.wait_for(std::chrono::seconds(1)) == std::future_status::ready);
    REQUIRE(captureDestroyed.wait_for(std::chrono::seconds(1)) == std::future_status::ready);
    releaseWorkerPromise.set_value();
    executor.shutdown(ExecutorShutdownPolicy::cancelPending);
}

TEST_CASE("executor: unique inline executor may destroy itself from its callback") {
    auto executor = std::make_unique<InlineExecutor>();
    auto* rawExecutor = executor.get();

    REQUIRE(rawExecutor->execute([&](std::stop_token) { executor.reset(); }));
    REQUIRE_FALSE(executor);
}

TEST_CASE("executor: last owner may be released from its managed callback") {
    auto executor = std::make_shared<ManagedExecutor>(2);
    std::weak_ptr<ManagedExecutor> weakExecutor = executor;
    std::promise<void> releasedPromise;
    auto released = releasedPromise.get_future();

    REQUIRE(executor->execute([owner = executor, &releasedPromise](std::stop_token) mutable {
        owner.reset();
        releasedPromise.set_value();
    }));
    executor.reset();

    REQUIRE(released.wait_for(std::chrono::seconds(1)) == std::future_status::ready);
    REQUIRE(weakExecutor.expired());
}

TEST_CASE("executor: incarnation reset cannot race a guarded callback") {
    TestChunk chunk;
    chunk.resetIncarnation({1, 2});
    const auto token = chunk.incarnation();
    std::promise<void> callbackEnteredPromise;
    auto callbackEntered = callbackEnteredPromise.get_future();
    std::promise<void> releaseCallbackPromise;
    auto releaseCallback = releaseCallbackPromise.get_future().share();
    auto callback = guardIncarnation(chunk, token, [&] {
        callbackEnteredPromise.set_value();
        releaseCallback.wait();
    });

    bool callbackAccepted{};
    std::jthread callbackThread([&] { callbackAccepted = callback(); });
    callbackEntered.wait();
    auto reset = std::async(std::launch::async, [&] { chunk.resetIncarnation({3, 4}); });
    REQUIRE(reset.wait_for(std::chrono::milliseconds(20)) == std::future_status::timeout);
    releaseCallbackPromise.set_value();
    callbackThread.join();
    REQUIRE(callbackAccepted);
    REQUIRE(reset.wait_for(std::chrono::seconds(1)) == std::future_status::ready);
}
