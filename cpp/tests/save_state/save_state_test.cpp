// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0

#include <layerprocgen/save_state/save_state.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {
using runevision::common::Point;
using runevision::common::Point3;
using runevision::save_state::ErrorCode;
using runevision::save_state::SaveState;
using Bytes = std::vector<std::uint8_t>;

TEST_CASE("save state round-trips every supported keyed store") {
    SaveState original;
    original.set_bool_values(-7, {true, false, true});
    original.set_int_values(4, {-1, 0, 2'000'000'000});
    original.set_point_values(12, {{1, -2}, {3, 4}});
    original.set_point3_values(-19, {{5, 6, 7}, {-8, -9, -10}});

    const auto encoded = original.to_bytes();
    REQUIRE(encoded);
    const auto decoded = SaveState::from_bytes(encoded.value());
    REQUIRE(decoded);

    CHECK(decoded.value() == original);
    REQUIRE(decoded.value().bool_values(-7) != nullptr);
    CHECK(*decoded.value().bool_values(-7) == std::vector<bool>{true, false, true});
    CHECK(decoded.value().int_values(999) == nullptr);
}

TEST_CASE("save state encoding is independent of insertion order") {
    SaveState first;
    first.set_int_values(9, {90});
    first.set_int_values(-2, {-20});
    first.set_bool_values(3, {false, true});

    SaveState second;
    second.set_bool_values(3, {false, true});
    second.set_int_values(-2, {-20});
    second.set_int_values(9, {90});

    REQUIRE(first.to_bytes());
    REQUIRE(second.to_bytes());
    CHECK(first.to_bytes().value() == second.to_bytes().value());
}

TEST_CASE("save state has a stable version-one golden encoding") {
    SaveState state;
    state.set_bool_values(-2, {true, false});

    const Bytes golden{
        'L', 'P', 'C', 'G', 'S', 'A', 'V', 'E',
        0x01, 0x00, 0x10, 0x00, 0x2a, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
        0xfe, 0xff, 0xff, 0xff, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };

    const auto encoded = state.to_bytes();
    REQUIRE(encoded);
    CHECK(encoded.value() == golden);
    const auto decoded = SaveState::from_bytes(golden);
    REQUIRE(decoded);
    CHECK(decoded.value() == state);
}

TEST_CASE("save state rejects every truncated prefix") {
    SaveState state;
    state.set_point3_values(1, {{2, 3, 4}});
    const auto encoded = state.to_bytes();
    REQUIRE(encoded);

    for (std::size_t length = 0; length < encoded.value().size(); ++length) {
        const Bytes prefix(encoded.value().begin(), encoded.value().begin() + static_cast<std::ptrdiff_t>(length));
        INFO("prefix length: " << length);
        CHECK_FALSE(SaveState::from_bytes(prefix));
    }
}

TEST_CASE("save state validates header and payload structure") {
    SaveState state;
    state.set_bool_values(1, {true});
    state.set_int_values(2, {3});
    auto bytes = state.to_bytes().value();

    SECTION("magic") {
        bytes[0] ^= 0xff;
        const auto result = SaveState::from_bytes(bytes);
        REQUIRE_FALSE(result);
        CHECK(result.error().code == ErrorCode::invalid_magic);
    }
    SECTION("version") {
        bytes[8] = 2;
        const auto result = SaveState::from_bytes(bytes);
        REQUIRE_FALSE(result);
        CHECK(result.error().code == ErrorCode::unsupported_version);
    }
    SECTION("header size") {
        bytes[10] = 15;
        CHECK_FALSE(SaveState::from_bytes(bytes));
    }
    SECTION("declared payload length") {
        ++bytes[12];
        CHECK_FALSE(SaveState::from_bytes(bytes));
    }
    SECTION("trailing bytes") {
        bytes.push_back(0);
        CHECK_FALSE(SaveState::from_bytes(bytes));
    }
    SECTION("section type") {
        bytes[16] = 9;
        CHECK_FALSE(SaveState::from_bytes(bytes));
    }
    SECTION("section reserved bytes") {
        bytes[17] = 1;
        CHECK_FALSE(SaveState::from_bytes(bytes));
    }
    SECTION("invalid bool representation") {
        bytes[32] = 2;
        CHECK_FALSE(SaveState::from_bytes(bytes));
    }
}

TEST_CASE("save state rejects duplicate keys and unreasonable counts") {
    SaveState state;
    state.set_bool_values(1, {});
    state.set_bool_values(2, {});
    auto duplicate = state.to_bytes().value();
    std::copy_n(duplicate.begin() + 24, 4, duplicate.begin() + 32);
    CHECK_FALSE(SaveState::from_bytes(duplicate));

    auto huge = SaveState{}.to_bytes().value();
    std::fill(huge.begin() + 20, huge.begin() + 24, 0xff);
    CHECK_FALSE(SaveState::from_bytes(huge));
}

TEST_CASE("save state writes and reads files through the Result API") {
    const auto path = std::filesystem::temp_directory_path() / "layerprocgen-save-state-test.bin";
    const auto temp_path = std::filesystem::path(path.string() + ".tmp");
    std::filesystem::remove(path);
    std::filesystem::remove(temp_path);

    SaveState state;
    state.set_point_values(77, {{-1, 8}});
    const auto saved = state.save_file(path);
    REQUIRE(saved);
    CHECK(std::filesystem::exists(path));
    CHECK_FALSE(std::filesystem::exists(temp_path));

    const auto loaded = SaveState::load_file(path);
    REQUIRE(loaded);
    CHECK(loaded.value() == state);

    SaveState replacement;
    replacement.set_int_values(-5, {6, 7});
    REQUIRE(replacement.save_file(path));
    const auto reloaded = SaveState::load_file(path);
    REQUIRE(reloaded);
    CHECK(reloaded.value() == replacement);
    CHECK_FALSE(std::filesystem::exists(temp_path));
    std::filesystem::remove(path);

    const auto missing = SaveState::load_file(path);
    REQUIRE_FALSE(missing);
    CHECK(missing.error().code == ErrorCode::io_error);
}
}
