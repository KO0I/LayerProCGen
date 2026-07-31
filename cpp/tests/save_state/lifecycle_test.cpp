// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#include <catch2/catch_test_macros.hpp>

#include <layerprocgen/save_state/lifecycle.hpp>

#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
using runevision::common::Point;
using runevision::common::Point3;
using runevision::save_state::LiveState;
using runevision::save_state::SaveState;
using runevision::save_state::StateBindings;
using runevision::save_state::StateObject;
using runevision::save_state::StateValue;

TEST_CASE("missing keyed values restore every supported type to its declared default") {
    LiveState live;
    StateValue<bool> enabled{true};
    StateValue<std::int32_t> count{-4};
    StateValue<Point> cell{{2, 3}};
    StateValue<Point3> voxel{{5, 6, 7}};

    enabled = false;
    count = 99;
    cell = {-1, -2};
    voxel = {-3, -4, -5};

    live.restore(17, StateBindings{{&enabled}, {&count}, {&cell}, {&voxel}});

    CHECK(enabled.value() == true);
    CHECK(count.value() == -4);
    CHECK(cell.value() == Point{2, 3});
    CHECK(voxel.value() == Point3{5, 6, 7});
}

TEST_CASE("state object loads immediately and follows live reload and reset notifications") {
    SaveState initial;
    initial.set_bool_values(41, {false});
    initial.set_int_values(41, {12});
    initial.set_point_values(41, {{8, 9}});
    initial.set_point3_values(41, {{1, 2, 3}});
    LiveState live{std::move(initial)};

    StateValue<bool> enabled{true};
    StateValue<std::int32_t> count{-1};
    StateValue<Point> cell{{-2, -3}};
    StateValue<Point3> voxel{{-4, -5, -6}};
    StateObject object{live, 41, StateBindings{{&enabled}, {&count}, {&cell}, {&voxel}}};

    CHECK(enabled.value() == false);
    CHECK(count.value() == 12);
    CHECK(cell.value() == Point{8, 9});
    CHECK(voxel.value() == Point3{1, 2, 3});

    SaveState replacement;
    replacement.set_bool_values(41, {true});
    replacement.set_int_values(41, {27});
    replacement.set_point_values(41, {{10, 11}});
    replacement.set_point3_values(41, {{12, 13, 14}});
    live.reload(std::move(replacement));
    CHECK(enabled.value() == true);
    CHECK(count.value() == 27);
    CHECK(cell.value() == Point{10, 11});
    CHECK(voxel.value() == Point3{12, 13, 14});

    live.reset();
    CHECK(enabled.value() == true);
    CHECK(count.value() == -1);
    CHECK(cell.value() == Point{-2, -3});
    CHECK(voxel.value() == Point3{-4, -5, -6});
}

TEST_CASE("live save asks registered state objects to store current values") {
    LiveState live;
    StateValue<bool> enabled{false};
    StateValue<std::int32_t> count{3};
    StateObject object{live, 12, StateBindings{{&enabled}, {&count}, {}, {}}};
    enabled = true;
    count = 81;

    live.save_live();

    REQUIRE(live.stored().bool_values(12) != nullptr);
    REQUIRE(live.stored().int_values(12) != nullptr);
    CHECK(*live.stored().bool_values(12) == SaveState::BoolValues{true});
    CHECK(*live.stored().int_values(12) == SaveState::IntValues{81});
}

TEST_CASE("unregister stops state object notifications without saving") {
    SaveState stored;
    stored.set_int_values(5, {10});
    LiveState live{std::move(stored)};
    StateValue<std::int32_t> value{1};
    StateObject object{live, 5, StateBindings{{}, {&value}, {}, {}}};
    REQUIRE(value.value() == 10);

    object.unregister();
    value = 77;
    live.reset();

    CHECK(value.value() == 77);
    CHECK(live.stored().int_values(5) == nullptr);
}

TEST_CASE("recycle saves current values before unregistering") {
    LiveState live;
    StateValue<std::int32_t> value{3};
    StateObject object{live, -8, StateBindings{{}, {&value}, {}, {}}};
    value = 44;

    object.recycle();
    REQUIRE(live.stored().int_values(-8) != nullptr);
    CHECK(*live.stored().int_values(-8) == SaveState::IntValues{44});

    value = 91;
    live.reset();
    CHECK(value.value() == 91);
}

TEST_CASE("callback tokens are move-only and callback mutation is deferred deterministically") {
    using Token = LiveState::CallbackToken;
    STATIC_CHECK_FALSE(std::is_copy_constructible_v<Token>);
    STATIC_CHECK_FALSE(std::is_copy_assignable_v<Token>);
    STATIC_CHECK(std::is_move_constructible_v<Token>);
    STATIC_CHECK(std::is_move_assignable_v<Token>);

    LiveState live;
    std::vector<int> calls;
    Token second;
    Token added;
    auto first = live.register_callbacks({}, [&] {
        calls.push_back(1);
        second.reset();
        added = live.register_callbacks({}, [&] { calls.push_back(3); });
    });
    second = live.register_callbacks({}, [&] { calls.push_back(2); });

    live.reset();
    CHECK(calls == std::vector<int>{1, 2});

    calls.clear();
    live.reset();
    CHECK(calls == std::vector<int>{1, 3});
}

} // namespace
