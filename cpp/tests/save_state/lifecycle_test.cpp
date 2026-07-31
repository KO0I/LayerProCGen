// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#include <catch2/catch_test_macros.hpp>

#include <layerprocgen/save_state/lifecycle.hpp>

#include <cstdint>
#include <memory>
#include <stdexcept>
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

TEST_CASE("stored length mismatches update only the common prefix like the C sharp implementation") {
    SaveState stored;
    stored.set_bool_values(1, {true});
    stored.set_int_values(1, {4});
    stored.set_point_values(1, {{5, 6}});
    stored.set_point3_values(1, {{7, 8, 9}});
    stored.set_bool_values(2, {false, true});
    stored.set_int_values(2, {10, 11});
    stored.set_point_values(2, {{12, 13}, {14, 15}});
    stored.set_point3_values(2, {{16, 17, 18}, {19, 20, 21}});
    LiveState live{std::move(stored)};

    StateValue<bool> bool_first{false}, bool_trailing{false};
    StateValue<std::int32_t> int_first{-1}, int_trailing{-2};
    StateValue<Point> point_first{{-1, -1}}, point_trailing{{-2, -2}};
    StateValue<Point3> point3_first{{-1, -1, -1}}, point3_trailing{{-2, -2, -2}};
    live.restore(1, StateBindings{{&bool_first, &bool_trailing},
                                  {&int_first, &int_trailing},
                                  {&point_first, &point_trailing},
                                  {&point3_first, &point3_trailing}});

    CHECK(bool_first.value() == true);
    CHECK(bool_trailing.value() == false);
    CHECK(int_first.value() == 4);
    CHECK(int_trailing.value() == -2);
    CHECK(point_first.value() == Point{5, 6});
    CHECK(point_trailing.value() == Point{-2, -2});
    CHECK(point3_first.value() == Point3{7, 8, 9});
    CHECK(point3_trailing.value() == Point3{-2, -2, -2});

    live.restore(2, StateBindings{{&bool_first}, {&int_first}, {&point_first}, {&point3_first}});
    CHECK(bool_first.value() == false);
    CHECK(int_first.value() == 10);
    CHECK(point_first.value() == Point{12, 13});
    CHECK(point3_first.value() == Point3{16, 17, 18});
}

TEST_CASE("null bindings are rejected before restore or store can dereference them") {
    StateValue<bool> valid{true};
    const StateBindings bindings{{&valid, nullptr}, {}, {}, {}};
    LiveState missing;
    CHECK_THROWS_AS(missing.restore(1, bindings), std::invalid_argument);
    CHECK_THROWS_AS(missing.store(1, bindings), std::invalid_argument);
    CHECK_THROWS_AS(StateObject(missing, 1, bindings), std::invalid_argument);

    SaveState stored;
    stored.set_bool_values(1, {false, true});
    LiveState present{std::move(stored)};
    CHECK_THROWS_AS(present.restore(1, bindings), std::invalid_argument);
}

TEST_CASE("typed global values use independent stores and default missing values") {
    LiveState live;
    CHECK(live.get_global<bool>(7) == false);
    CHECK(live.get_global<std::int32_t>(7) == 0);
    CHECK(live.get_global<Point>(7) == Point{});
    CHECK(live.get_global<Point3>(7) == Point3{});

    live.set_global<bool>(7, true);
    live.set_global<std::int32_t>(7, -12);
    live.set_global<Point>(7, {3, 4});
    live.set_global<Point3>(7, {5, 6, 7});

    CHECK(live.get_global<bool>(7) == true);
    CHECK(live.get_global<std::int32_t>(7) == -12);
    CHECK(live.get_global<Point>(7) == Point{3, 4});
    CHECK(live.get_global<Point3>(7) == Point3{5, 6, 7});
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
    live.reset();
    enabled = true;
    count = 81;

    live.save_live();

    REQUIRE(live.stored().bool_values(12) != nullptr);
    REQUIRE(live.stored().int_values(12) != nullptr);
    CHECK(*live.stored().bool_values(12) == SaveState::BoolValues{true});
    CHECK(*live.stored().int_values(12) == SaveState::IntValues{81});
}

TEST_CASE("live save is suppressed until the first reset or reload") {
    LiveState live;
    int saves = 0;
    auto callbacks = live.register_callbacks([&] { ++saves; }, {});

    live.save_live();
    CHECK(saves == 0);
    live.reload({});
    live.save_live();
    CHECK(saves == 1);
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

TEST_CASE("callback tokens are move-only and removals take effect during notification") {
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
        if (!added) added = live.register_callbacks({}, [&] { calls.push_back(3); });
    });
    second = live.register_callbacks({}, [&] { calls.push_back(2); });

    live.reset();
    CHECK(calls == std::vector<int>{1});

    calls.clear();
    live.reset();
    CHECK(calls == std::vector<int>{1, 3});
}

TEST_CASE("a callback can destroy a later state object without invoking its stale callback") {
    LiveState live;
    StateValue<std::int32_t> value{3};
    std::unique_ptr<StateObject> later;
    auto first = live.register_callbacks({}, [&] { later.reset(); });
    later = std::make_unique<StateObject>(live, 9, StateBindings{{}, {&value}, {}, {}});
    value = 99;

    live.reset();

    CHECK_FALSE(later);
    CHECK(value.value() == 99);
}

TEST_CASE("a reset load callback can destroy its own uniquely owned live state") {
    auto live = std::make_unique<LiveState>();
    auto token = live->register_callbacks({}, [&] { live.reset(); });
    auto* raw = live.get();

    raw->reset();

    CHECK_FALSE(live);
    CHECK_FALSE(token);
}

TEST_CASE("a reload load callback can destroy its own uniquely owned live state") {
    auto live = std::make_unique<LiveState>();
    auto token = live->register_callbacks({}, [&] { live.reset(); });
    auto* raw = live.get();

    raw->reload({});

    CHECK_FALSE(live);
    CHECK_FALSE(token);
}

TEST_CASE("state objects and live state are safe in either destruction order") {
    StateValue<std::int32_t> value{2};
    std::unique_ptr<StateObject> object;
    {
        auto live = std::make_unique<LiveState>();
        object = std::make_unique<StateObject>(*live, 5, StateBindings{{}, {&value}, {}, {}});
        live.reset();
    }

    CHECK_FALSE(object->registered());
    object->save();
    object->load();
    object->recycle();
    object.reset();

    LiveState live;
    {
        StateObject short_lived{live, 6, StateBindings{{}, {&value}, {}, {}}};
    }
    live.reset();
    SUCCEED();
}

TEST_CASE("destroyed bound values make registered state callbacks inert") {
    LiveState live;
    auto value = std::make_unique<StateValue<std::int32_t>>(2);
    StateObject object{live, 5, StateBindings{{}, {value.get()}, {}, {}}};
    value.reset();

    live.reset();
    live.save_live();
    SUCCEED();
}

} // namespace
