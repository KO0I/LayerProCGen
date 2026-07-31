#include <catch2/catch_test_macros.hpp>
#include <layerprocgen/core/work_tracker.hpp>

using runevision::layerprocgen::WorkTracker;

TEST_CASE("WorkTracker uses the greater of estimated and needed work") {
    WorkTracker tracker;
    tracker.start();
    tracker.addEstimated("chunk", 2.0);
    tracker.addNeeded("chunk", 5.0);
    tracker.addDone("chunk", 2.0);
    REQUIRE(tracker.progress() == 0.4);
}

TEST_CASE("WorkTracker reports zero progress when no work is registered") {
    WorkTracker tracker;
    tracker.start();
    REQUIRE(tracker.progress() == 0.0);
}
