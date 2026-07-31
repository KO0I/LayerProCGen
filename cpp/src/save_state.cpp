// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0

#include <layerprocgen/save_state/save_state.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <fstream>
#include <limits>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace runevision::save_state {
namespace {
constexpr std::array<std::uint8_t, 8> magic{'L', 'P', 'C', 'G', 'S', 'A', 'V', 'E'};
constexpr std::uint16_t format_version = 1;
constexpr std::uint16_t header_size = 16;
constexpr std::size_t maximum_file_size = 64U * 1024U * 1024U;
constexpr std::uint32_t maximum_entries = 1'000'000U;
constexpr std::uint32_t maximum_values = 16'000'000U;

Error malformed(std::string message) { return {ErrorCode::malformed_data, std::move(message)}; }

void append_u16(std::vector<std::uint8_t>& output, std::uint16_t value) {
    output.push_back(static_cast<std::uint8_t>(value));
    output.push_back(static_cast<std::uint8_t>(value >> 8U));
}

void append_u32(std::vector<std::uint8_t>& output, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        output.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

void append_i32(std::vector<std::uint8_t>& output, std::int32_t value) {
    append_u32(output, std::bit_cast<std::uint32_t>(value));
}

class Reader {
public:
    explicit Reader(const std::vector<std::uint8_t>& bytes) : bytes_(bytes) {}

    bool read_u8(std::uint8_t& value) {
        if (!require(1)) return false;
        value = bytes_[position_++];
        return true;
    }
    bool read_u16(std::uint16_t& value) {
        if (!require(2)) return false;
        value = static_cast<std::uint16_t>(bytes_[position_]) |
                static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes_[position_ + 1]) << 8U);
        position_ += 2;
        return true;
    }
    bool read_u32(std::uint32_t& value) {
        if (!require(4)) return false;
        value = 0;
        for (unsigned shift = 0; shift < 32; shift += 8) {
            value |= static_cast<std::uint32_t>(bytes_[position_++]) << shift;
        }
        return true;
    }
    bool read_i32(std::int32_t& value) {
        std::uint32_t bits{};
        if (!read_u32(bits)) return false;
        value = std::bit_cast<std::int32_t>(bits);
        return true;
    }
    bool skip_magic() {
        if (!require(magic.size())) return false;
        if (!std::equal(magic.begin(), magic.end(), bytes_.begin() + static_cast<std::ptrdiff_t>(position_))) {
            error_ = {ErrorCode::invalid_magic, "save-state magic does not match"};
            return false;
        }
        position_ += magic.size();
        return true;
    }
    [[nodiscard]] std::size_t position() const noexcept { return position_; }
    [[nodiscard]] std::size_t remaining() const noexcept { return bytes_.size() - position_; }
    [[nodiscard]] const Error& error() const noexcept { return error_; }
    void set_error(Error error) { if (!failed_) { error_ = std::move(error); failed_ = true; } }

private:
    bool require(std::size_t count) {
        if (count > bytes_.size() - position_) {
            error_ = {ErrorCode::truncated_data, "save-state data is truncated"};
            failed_ = true;
            return false;
        }
        return true;
    }

    const std::vector<std::uint8_t>& bytes_;
    std::size_t position_{};
    Error error_{};
    bool failed_{};
};

template <typename Values, typename WriteValue>
Result<void> append_section(std::vector<std::uint8_t>& output, std::uint8_t tag,
                            const std::unordered_map<std::int32_t, Values>& store,
                            WriteValue write_value) {
    if (store.size() > maximum_entries) {
        return Error{ErrorCode::size_limit_exceeded, "too many keyed entries"};
    }
    output.insert(output.end(), {tag, 0, 0, 0});
    append_u32(output, static_cast<std::uint32_t>(store.size()));

    std::vector<std::int32_t> keys;
    keys.reserve(store.size());
    for (const auto& [key, values] : store) {
        (void)values;
        keys.push_back(key);
    }
    std::sort(keys.begin(), keys.end());
    for (const auto key : keys) {
        const auto& values = store.at(key);
        if (values.size() > maximum_values) {
            return Error{ErrorCode::size_limit_exceeded, "too many values in keyed entry"};
        }
        append_i32(output, key);
        append_u32(output, static_cast<std::uint32_t>(values.size()));
        for (const auto& value : values) write_value(output, value);
        if (output.size() > maximum_file_size) {
            return Error{ErrorCode::size_limit_exceeded, "encoded save state exceeds size limit"};
        }
    }
    return {};
}

// vector<bool> exposes proxy references, so it needs a separate loop.
Result<void> append_bool_section(std::vector<std::uint8_t>& output,
                                 const std::unordered_map<std::int32_t, SaveState::BoolValues>& store) {
    if (store.size() > maximum_entries) return Error{ErrorCode::size_limit_exceeded, "too many keyed entries"};
    output.insert(output.end(), {1, 0, 0, 0});
    append_u32(output, static_cast<std::uint32_t>(store.size()));
    std::vector<std::int32_t> keys;
    keys.reserve(store.size());
    for (const auto& [key, values] : store) { (void)values; keys.push_back(key); }
    std::sort(keys.begin(), keys.end());
    for (const auto key : keys) {
        const auto& values = store.at(key);
        if (values.size() > maximum_values) return Error{ErrorCode::size_limit_exceeded, "too many values in keyed entry"};
        append_i32(output, key);
        append_u32(output, static_cast<std::uint32_t>(values.size()));
        for (const bool value : values) output.push_back(value ? 1U : 0U);
        if (output.size() > maximum_file_size) return Error{ErrorCode::size_limit_exceeded, "encoded save state exceeds size limit"};
    }
    return {};
}

template <typename Values, typename ReadValue>
bool read_section(Reader& reader, std::uint8_t expected_tag,
                  std::unordered_map<std::int32_t, Values>& store, std::size_t bytes_per_value,
                  ReadValue read_value) {
    std::uint8_t tag{}, reserved1{}, reserved2{}, reserved3{};
    std::uint32_t entry_count{};
    if (!reader.read_u8(tag) || !reader.read_u8(reserved1) || !reader.read_u8(reserved2) ||
        !reader.read_u8(reserved3) || !reader.read_u32(entry_count)) return false;
    if (tag != expected_tag || reserved1 != 0 || reserved2 != 0 || reserved3 != 0) {
        reader.set_error(malformed("invalid save-state section header"));
        return false;
    }
    if (entry_count > maximum_entries) {
        reader.set_error({ErrorCode::size_limit_exceeded, "too many keyed entries"});
        return false;
    }
    for (std::uint32_t entry = 0; entry < entry_count; ++entry) {
        std::int32_t key{};
        std::uint32_t value_count{};
        if (!reader.read_i32(key) || !reader.read_u32(value_count)) return false;
        if (value_count > maximum_values) {
            reader.set_error({ErrorCode::size_limit_exceeded, "too many values in keyed entry"});
            return false;
        }
        if (value_count > reader.remaining() / bytes_per_value) {
            reader.set_error({ErrorCode::truncated_data, "save-state value array is truncated"});
            return false;
        }
        if (store.contains(key)) {
            reader.set_error(malformed("duplicate key in save-state section"));
            return false;
        }
        Values values;
        values.reserve(value_count);
        for (std::uint32_t index = 0; index < value_count; ++index) {
            typename Values::value_type value{};
            if (!read_value(reader, value)) return false;
            values.push_back(value);
        }
        store.emplace(key, std::move(values));
    }
    return true;
}

std::filesystem::path temporary_path_for(const std::filesystem::path& path) {
    static std::atomic<std::uint64_t> sequence{};
    const auto token = sequence.fetch_add(1, std::memory_order_relaxed);
    auto temporary = path;
#ifdef _WIN32
    temporary += L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(token);
#else
    temporary += ".tmp." + std::to_string(getpid()) + "." + std::to_string(token);
#endif
    return temporary;
}

Result<void> replace_atomically(const std::filesystem::path& temporary, const std::filesystem::path& destination) {
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return Error{ErrorCode::io_error, "could not atomically replace save-state file"};
    }
#else
    std::error_code error;
    std::filesystem::rename(temporary, destination, error);
    if (error) return Error{ErrorCode::io_error, "could not atomically replace save-state file: " + error.message()};
#endif
    return {};
}
} // namespace

const SaveState::BoolValues* SaveState::bool_values(std::int32_t key) const noexcept {
    const auto found = bools_.find(key); return found == bools_.end() ? nullptr : &found->second;
}
const SaveState::IntValues* SaveState::int_values(std::int32_t key) const noexcept {
    const auto found = ints_.find(key); return found == ints_.end() ? nullptr : &found->second;
}
const SaveState::PointValues* SaveState::point_values(std::int32_t key) const noexcept {
    const auto found = points_.find(key); return found == points_.end() ? nullptr : &found->second;
}
const SaveState::Point3Values* SaveState::point3_values(std::int32_t key) const noexcept {
    const auto found = points3_.find(key); return found == points3_.end() ? nullptr : &found->second;
}

void SaveState::clear() noexcept { bools_.clear(); ints_.clear(); points_.clear(); points3_.clear(); }

Result<std::vector<std::uint8_t>> SaveState::to_bytes() const {
    std::vector<std::uint8_t> payload;
    if (auto result = append_bool_section(payload, bools_); !result) return result.error();
    if (auto result = append_section(payload, 2, ints_, [](auto& out, std::int32_t value) { append_i32(out, value); }); !result) return result.error();
    if (auto result = append_section(payload, 3, points_, [](auto& out, const common::Point& value) { append_i32(out, value.x); append_i32(out, value.y); }); !result) return result.error();
    if (auto result = append_section(payload, 4, points3_, [](auto& out, const common::Point3& value) { append_i32(out, value.x); append_i32(out, value.y); append_i32(out, value.z); }); !result) return result.error();
    if (payload.size() > maximum_file_size - header_size ||
        payload.size() > std::numeric_limits<std::uint32_t>::max()) {
        return Error{ErrorCode::size_limit_exceeded, "payload is too large"};
    }

    std::vector<std::uint8_t> output;
    output.reserve(header_size + payload.size());
    output.insert(output.end(), magic.begin(), magic.end());
    append_u16(output, format_version);
    append_u16(output, header_size);
    append_u32(output, static_cast<std::uint32_t>(payload.size()));
    output.insert(output.end(), payload.begin(), payload.end());
    return output;
}

Result<SaveState> SaveState::from_bytes(const std::vector<std::uint8_t>& bytes) {
    if (bytes.size() > maximum_file_size) return Error{ErrorCode::size_limit_exceeded, "save-state file exceeds size limit"};
    Reader reader(bytes);
    std::uint16_t version{}, encoded_header_size{};
    std::uint32_t payload_size{};
    if (!reader.skip_magic() || !reader.read_u16(version) || !reader.read_u16(encoded_header_size) || !reader.read_u32(payload_size)) return reader.error();
    if (version != format_version) return Error{ErrorCode::unsupported_version, "unsupported save-state version"};
    if (encoded_header_size != header_size) return malformed("invalid save-state header size");
    if (payload_size != bytes.size() - header_size) return malformed("declared payload size does not match input size");

    SaveState state;
    const auto read_i32_value = [](Reader& input, std::int32_t& value) { return input.read_i32(value); };
    const auto read_bool = [](Reader& input, bool& value) {
        std::uint8_t encoded{};
        if (!input.read_u8(encoded)) return false;
        if (encoded > 1) { input.set_error(malformed("bool value must be zero or one")); return false; }
        value = encoded == 1;
        return true;
    };
    const auto read_point = [](Reader& input, common::Point& value) { return input.read_i32(value.x) && input.read_i32(value.y); };
    const auto read_point3 = [](Reader& input, common::Point3& value) { return input.read_i32(value.x) && input.read_i32(value.y) && input.read_i32(value.z); };
    if (!read_section(reader, 1, state.bools_, 1, read_bool) ||
        !read_section(reader, 2, state.ints_, 4, read_i32_value) ||
        !read_section(reader, 3, state.points_, 8, read_point) ||
        !read_section(reader, 4, state.points3_, 12, read_point3)) return reader.error();
    if (reader.position() != bytes.size()) return malformed("save-state payload has trailing data");
    return state;
}

Result<void> SaveState::save_file(const std::filesystem::path& path) const {
    const auto encoded = to_bytes();
    if (!encoded) return encoded.error();
    const auto temporary = temporary_path_for(path);
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) return Error{ErrorCode::io_error, "could not open temporary save-state file"};
        output.write(reinterpret_cast<const char*>(encoded.value().data()), static_cast<std::streamsize>(encoded.value().size()));
        output.flush();
        if (!output) {
            output.close();
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return Error{ErrorCode::io_error, "could not write temporary save-state file"};
        }
    }
    const auto replaced = replace_atomically(temporary, path);
    if (!replaced) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return replaced.error();
    }
    return {};
}

Result<SaveState> SaveState::load_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) return Error{ErrorCode::io_error, "could not open save-state file"};
    const auto end = input.tellg();
    if (end < 0) return Error{ErrorCode::io_error, "could not determine save-state file size"};
    const auto size = static_cast<std::uint64_t>(end);
    if (size > maximum_file_size) return Error{ErrorCode::size_limit_exceeded, "save-state file exceeds size limit"};
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!bytes.empty()) input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!input) return Error{ErrorCode::io_error, "could not read save-state file"};
    return from_bytes(bytes);
}

} // namespace runevision::save_state
