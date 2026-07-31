// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <layerprocgen/common/point.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace runevision::save_state {

enum class ErrorCode {
    invalid_magic,
    unsupported_version,
    malformed_data,
    truncated_data,
    size_limit_exceeded,
    io_error,
};

struct Error {
    ErrorCode code{};
    std::string message;
};

template <typename T>
class Result {
public:
    Result(T value) : storage_(std::move(value)) {}
    Result(Error error) : storage_(std::move(error)) {}

    [[nodiscard]] explicit operator bool() const noexcept { return std::holds_alternative<T>(storage_); }
    [[nodiscard]] T& value() & { return std::get<T>(storage_); }
    [[nodiscard]] const T& value() const& { return std::get<T>(storage_); }
    [[nodiscard]] T&& value() && { return std::get<T>(std::move(storage_)); }
    [[nodiscard]] const Error& error() const& { return std::get<Error>(storage_); }

private:
    std::variant<T, Error> storage_;
};

template <>
class Result<void> {
public:
    Result() = default;
    Result(Error error) : error_(std::move(error)), ok_(false) {}

    [[nodiscard]] explicit operator bool() const noexcept { return ok_; }
    [[nodiscard]] const Error& error() const noexcept { return error_; }

private:
    Error error_{};
    bool ok_{true};
};

class SaveState {
public:
    using BoolValues = std::vector<bool>;
    using IntValues = std::vector<std::int32_t>;
    using PointValues = std::vector<common::Point>;
    using Point3Values = std::vector<common::Point3>;

    void set_bool_values(std::int32_t key, BoolValues values) { bools_[key] = std::move(values); }
    void set_int_values(std::int32_t key, IntValues values) { ints_[key] = std::move(values); }
    void set_point_values(std::int32_t key, PointValues values) { points_[key] = std::move(values); }
    void set_point3_values(std::int32_t key, Point3Values values) { points3_[key] = std::move(values); }

    [[nodiscard]] const BoolValues* bool_values(std::int32_t key) const noexcept;
    [[nodiscard]] const IntValues* int_values(std::int32_t key) const noexcept;
    [[nodiscard]] const PointValues* point_values(std::int32_t key) const noexcept;
    [[nodiscard]] const Point3Values* point3_values(std::int32_t key) const noexcept;

    void clear() noexcept;
    [[nodiscard]] bool operator==(const SaveState&) const = default;

    [[nodiscard]] Result<std::vector<std::uint8_t>> to_bytes() const;
    [[nodiscard]] static Result<SaveState> from_bytes(const std::vector<std::uint8_t>& bytes);
    [[nodiscard]] Result<void> save_file(const std::filesystem::path& path) const;
    [[nodiscard]] static Result<SaveState> load_file(const std::filesystem::path& path);

private:
    std::unordered_map<std::int32_t, BoolValues> bools_;
    std::unordered_map<std::int32_t, IntValues> ints_;
    std::unordered_map<std::int32_t, PointValues> points_;
    std::unordered_map<std::int32_t, Point3Values> points3_;
};

} // namespace runevision::save_state
