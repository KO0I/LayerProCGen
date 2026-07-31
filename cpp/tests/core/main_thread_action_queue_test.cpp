#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/core/main_thread_action_queue.hpp>

#include <atomic>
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