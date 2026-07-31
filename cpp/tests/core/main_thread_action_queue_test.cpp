#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/core/main_thread_action_queue.hpp>

#include <atomic>
#include <future>
#include <limits>
#include <thread>
#include <utility>
#include <vector>

using runevision::layerprocgen::MainThreadActionQueue;

TEST_CASE("MainThreadActionQueue processes regular actions in FIFO order") {
    MainThreadActionQueue queue;
    std::vector<int> processed;

    queue.enqueue([&] { processed.push_back(1); });
    queue.enqueue([&] { processed.push_back(2); });

    REQUIRE(queue.queueCount() == 2);
    REQUIRE_FALSE(queue.idle());
    REQUIRE(queue.process(2) == 2);
    REQUIRE(processed == std::vector{1, 2});
    REQUIRE(queue.idle());
}

TEST_CASE("MainThreadActionQueue prioritizes fast-track actions within the action budget") {
    MainThreadActionQueue queue;
    std::vector<int> processed;

    queue.enqueue([&] { processed.push_back(3); });
    queue.enqueueFastTrack([&] { processed.push_back(1); });
    queue.enqueueFastTrack([&] { processed.push_back(2); });

    REQUIRE(queue.process(1) == 1);
    REQUIRE(processed == std::vector{1});
    REQUIRE(queue.queueCount() == 2);

    REQUIRE(queue.process(2) == 2);
    REQUIRE(processed == std::vector{1, 2, 3});
}

TEST_CASE("MainThreadActionQueue processes all next-frame actions before budgeted queues") {
    MainThreadActionQueue queue;
    std::vector<int> processed;

    queue.enqueue([&] { processed.push_back(4); });
    queue.enqueueFastTrack([&] { processed.push_back(3); });
    queue.enqueueNextFrame([&] { processed.push_back(1); });
    queue.enqueueNextFrame([&] { processed.push_back(2); });

    REQUIRE(queue.process(1) == 3);
    REQUIRE(processed == std::vector{1, 2, 3});
    REQUIRE(queue.queueCount() == 1);
}

TEST_CASE("MainThreadActionQueue defers next-frame actions enqueued during processing") {
    MainThreadActionQueue queue;
    std::vector<int> processed;

    queue.enqueueNextFrame([&] {
        processed.push_back(1);
        queue.enqueueNextFrame([&] { processed.push_back(2); });
    });

    REQUIRE(queue.process(0) == 1);
    REQUIRE(processed == std::vector{1});
    REQUIRE(queue.queueCount() == 1);

    REQUIRE(queue.process(0) == 1);
    REQUIRE(processed == std::vector{1, 2});
    REQUIRE(queue.idle());
}

TEST_CASE("MainThreadActionQueue ignores recursive process calls") {
    MainThreadActionQueue queue;
    std::vector<int> processed;
    std::size_t recursiveResult = std::numeric_limits<std::size_t>::max();

    queue.enqueue([&] {
        processed.push_back(1);
        recursiveResult = queue.process(std::numeric_limits<std::size_t>::max());
        processed.push_back(2);
    });
    queue.enqueue([&] { processed.push_back(3); });

    REQUIRE(queue.process(std::numeric_limits<std::size_t>::max()) == 2);
    REQUIRE(recursiveResult == 0);
    REQUIRE(processed == std::vector{1, 2, 3});
    REQUIRE(queue.idle());
}

TEST_CASE("MainThreadActionQueue permits only one concurrent consumer") {
    MainThreadActionQueue queue;
    std::promise<void> callbackEnteredPromise;
    auto callbackEntered = callbackEnteredPromise.get_future();
    std::promise<void> releaseCallbackPromise;
    auto releaseCallback = releaseCallbackPromise.get_future().share();
    std::size_t firstResult{};
    std::atomic_size_t executed{};

    queue.enqueue([&] {
        callbackEnteredPromise.set_value();
        releaseCallback.wait();
        ++executed;
    });
    queue.enqueue([&] { ++executed; });

    std::jthread firstConsumer([&] { firstResult = queue.process(2); });
    callbackEntered.wait();
    const auto overlappingResult = queue.process(2);
    releaseCallbackPromise.set_value();
    firstConsumer.join();

    REQUIRE(overlappingResult == 0);
    REQUIRE(firstResult == 2);
    REQUIRE(executed.load() == 2);
    REQUIRE(queue.idle());
}

TEST_CASE("MainThreadActionQueue accepts concurrent enqueues") {
    MainThreadActionQueue queue;
    std::atomic_size_t executed{};
    constexpr std::size_t threadCount = 6;
    constexpr std::size_t actionsPerThread = 100;

    {
        std::vector<std::jthread> threads;
        threads.reserve(threadCount);
        for (std::size_t worker = 0; worker < threadCount; ++worker) {
            threads.emplace_back([&, worker] {
                for (std::size_t action = 0; action < actionsPerThread; ++action) {
                    auto callback = [&] { ++executed; };
                    if (worker % 3 == 0) {
                        queue.enqueue(std::move(callback));
                    } else if (worker % 3 == 1) {
                        queue.enqueueFastTrack(std::move(callback));
                    } else {
                        queue.enqueueNextFrame(std::move(callback));
                    }
                }
            });
        }
    }

    constexpr auto expected = threadCount * actionsPerThread;
    REQUIRE(queue.queueCount() == expected);
    REQUIRE(queue.process(std::numeric_limits<std::size_t>::max()) == expected);
    REQUIRE(executed.load() == expected);
    REQUIRE(queue.idle());
}