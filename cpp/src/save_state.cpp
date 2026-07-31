// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0

#include <layerprocgen/save_state/save_state.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <random>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace runevision::save_state {
namespace {
constexpr std::array<std::uint8_t, 8> magic{'L', 'P', 'C', 'G', 'S', 'A', 'V', 'E'};
constexpr std::uint16_t format_version = 1;
constexpr std::uint16_t header_size = 16;
constexpr std::size_t maximum_file_size = 64U * 1024U * 1024U;
constexpr std::size_t maximum_payload_size = maximum_file_size - header_size;
constexpr std::size_t section_header_size = 8;
constexpr std::size_t entry_header_size = 8;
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

Result<void> reserve_section_header(std::vector<std::uint8_t>& output) {
    if (output.size() > maximum_payload_size - section_header_size) {
        return Error{ErrorCode::size_limit_exceeded, "encoded save state exceeds size limit"};
    }
    output.reserve(output.size() + section_header_size);
    return {};
}

Result<void> reserve_entry(std::vector<std::uint8_t>& output, std::size_t value_count,
                           std::size_t bytes_per_value) {
    if (output.size() > maximum_payload_size - entry_header_size) {
        return Error{ErrorCode::size_limit_exceeded, "encoded save state exceeds size limit"};
    }
    const auto remaining = maximum_payload_size - output.size() - entry_header_size;
    if (value_count > remaining / bytes_per_value) {
        return Error{ErrorCode::size_limit_exceeded, "encoded save state exceeds size limit"};
    }
    const auto entry_size = entry_header_size + value_count * bytes_per_value;
    output.reserve(output.size() + entry_size);
    return {};
}

template <typename Values, typename WriteValue>
Result<void> append_section(std::vector<std::uint8_t>& output, std::uint8_t tag,
                            const std::unordered_map<std::int32_t, Values>& store,
                            std::size_t bytes_per_value, WriteValue write_value) {
    if (store.size() > maximum_entries) {
        return Error{ErrorCode::size_limit_exceeded, "too many keyed entries"};
    }
    if (auto result = reserve_section_header(output); !result) return result;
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
        if (auto result = reserve_entry(output, values.size(), bytes_per_value); !result) return result;
        append_i32(output, key);
        append_u32(output, static_cast<std::uint32_t>(values.size()));
        for (const auto& value : values) write_value(output, value);
    }
    return {};
}

// vector<bool> exposes proxy references, so it needs a separate loop.
Result<void> append_bool_section(std::vector<std::uint8_t>& output,
                                 const std::unordered_map<std::int32_t, SaveState::BoolValues>& store) {
    if (store.size() > maximum_entries) return Error{ErrorCode::size_limit_exceeded, "too many keyed entries"};
    if (auto result = reserve_section_header(output); !result) return result;
    output.insert(output.end(), {1, 0, 0, 0});
    append_u32(output, static_cast<std::uint32_t>(store.size()));
    std::vector<std::int32_t> keys;
    keys.reserve(store.size());
    for (const auto& [key, values] : store) { (void)values; keys.push_back(key); }
    std::sort(keys.begin(), keys.end());
    for (const auto key : keys) {
        const auto& values = store.at(key);
        if (values.size() > maximum_values) return Error{ErrorCode::size_limit_exceeded, "too many values in keyed entry"};
        if (auto result = reserve_entry(output, values.size(), 1); !result) return result;
        append_i32(output, key);
        append_u32(output, static_cast<std::uint32_t>(values.size()));
        for (const bool value : values) output.push_back(value ? 1U : 0U);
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

class TemporaryFile {
public:
#ifdef _WIN32
    TemporaryFile(std::filesystem::path path, HANDLE handle)
        : path_(std::move(path)), handle_(handle) {}
#else
    TemporaryFile(std::filesystem::path path, int descriptor)
        : path_(std::move(path)), descriptor_(descriptor) {}
#endif
    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;
    TemporaryFile(TemporaryFile&& other) noexcept
        : path_(std::move(other.path_)),
#ifdef _WIN32
          handle_(other.handle_),
#else
          descriptor_(other.descriptor_),
#endif
          cleanup_(other.cleanup_) {
#ifdef _WIN32
        other.handle_ = INVALID_HANDLE_VALUE;
#else
        other.descriptor_ = -1;
#endif
        other.cleanup_ = false;
    }
    TemporaryFile& operator=(TemporaryFile&&) = delete;
    ~TemporaryFile() {
        close_ignoring_errors();
        if (cleanup_) {
            std::error_code ignored;
            std::filesystem::remove(path_, ignored);
        }
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

    Result<void> write_all(const std::vector<std::uint8_t>& bytes) {
        std::size_t written = 0;
        while (written < bytes.size()) {
#ifdef _WIN32
            const auto remaining = bytes.size() - written;
            const auto chunk = static_cast<DWORD>(std::min<std::size_t>(remaining, std::numeric_limits<DWORD>::max()));
            DWORD count{};
            if (!WriteFile(handle_, bytes.data() + written, chunk, &count, nullptr) || count == 0) {
                return Error{ErrorCode::io_error, "could not write temporary save-state file"};
            }
            written += count;
#else
            const auto count = ::write(descriptor_, bytes.data() + written, bytes.size() - written);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) {
                return Error{ErrorCode::io_error, "could not write temporary save-state file"};
            }
            written += static_cast<std::size_t>(count);
#endif
        }
        return {};
    }

    Result<void> close() {
#ifdef _WIN32
        if (handle_ == INVALID_HANDLE_VALUE) return {};
        const auto handle = handle_;
        handle_ = INVALID_HANDLE_VALUE;
        if (!CloseHandle(handle)) return Error{ErrorCode::io_error, "could not close temporary save-state file"};
#else
        if (descriptor_ < 0) return {};
        const auto descriptor = descriptor_;
        descriptor_ = -1;
        if (::close(descriptor) != 0) return Error{ErrorCode::io_error, "could not close temporary save-state file"};
#endif
        return {};
    }

    void mark_replaced() noexcept { cleanup_ = false; }

private:
    void close_ignoring_errors() noexcept {
#ifdef _WIN32
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
#else
        if (descriptor_ >= 0) {
            ::close(descriptor_);
            descriptor_ = -1;
        }
#endif
    }

    std::filesystem::path path_;
#ifdef _WIN32
    HANDLE handle_{INVALID_HANDLE_VALUE};
#else
    int descriptor_{-1};
#endif
    bool cleanup_{true};
};

Result<TemporaryFile> create_temporary_sibling(const std::filesystem::path& destination) {
#ifdef _WIN32
    try {
        std::random_device random;
        constexpr wchar_t hexadecimal[] = L"0123456789abcdef";
        for (unsigned attempt = 0; attempt < 128; ++attempt) {
            std::wstring suffix = L".tmp.";
            for (unsigned word = 0; word < 4; ++word) {
                const auto random_word = static_cast<std::uint32_t>(random());
                for (unsigned shift = 32; shift != 0; shift -= 4) {
                    suffix.push_back(hexadecimal[(random_word >> (shift - 4)) & 0x0fU]);
                }
            }
            auto temporary = destination;
            temporary += suffix;
            const auto handle = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                            FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (handle != INVALID_HANDLE_VALUE) return TemporaryFile(std::move(temporary), handle);
            const auto error = GetLastError();
            if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS) {
                return Error{ErrorCode::io_error, "could not create temporary save-state file"};
            }
        }
    } catch (...) {
        return Error{ErrorCode::io_error, "could not generate a temporary save-state filename"};
    }
    return Error{ErrorCode::io_error, "could not create a unique temporary save-state file"};
#else
    // mkstemp creates with O_CREAT | O_EXCL, so an existing final-component
    // symlink is treated as a collision rather than followed.
    auto pattern = destination.string() + ".tmp.XXXXXX";
    std::vector<char> writable_pattern(pattern.begin(), pattern.end());
    writable_pattern.push_back('\0');
    const auto descriptor = mkstemp(writable_pattern.data());
    if (descriptor < 0) return Error{ErrorCode::io_error, "could not create temporary save-state file"};

    const std::filesystem::path temporary(writable_pattern.data());
    const auto descriptor_flags = fcntl(descriptor, F_GETFD);
    if (descriptor_flags < 0 || fcntl(descriptor, F_SETFD, descriptor_flags | FD_CLOEXEC) < 0) {
        ::close(descriptor);
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return Error{ErrorCode::io_error, "could not configure temporary save-state file"};
    }
    return TemporaryFile(temporary, descriptor);
#endif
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
    if (auto result = append_section(payload, 2, ints_, 4, [](auto& out, std::int32_t value) { append_i32(out, value); }); !result) return result.error();
    if (auto result = append_section(payload, 3, points_, 8, [](auto& out, const common::Point& value) { append_i32(out, value.x); append_i32(out, value.y); }); !result) return result.error();
    if (auto result = append_section(payload, 4, points3_, 12, [](auto& out, const common::Point3& value) { append_i32(out, value.x); append_i32(out, value.y); append_i32(out, value.z); }); !result) return result.error();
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

    auto temporary_result = create_temporary_sibling(path);
    if (!temporary_result) return temporary_result.error();
    auto& temporary = temporary_result.value();
    if (auto result = temporary.write_all(encoded.value()); !result) return result.error();
    if (auto result = temporary.close(); !result) return result.error();

    const auto replaced = replace_atomically(temporary.path(), path);
    if (!replaced) return replaced.error();
    temporary.mark_replaced();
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
