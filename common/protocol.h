#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <string_view>

namespace protocol {

inline constexpr std::array<std::uint8_t, 4> magic{'I', 'M', 'G', '1'};
inline constexpr std::string_view default_host = "127.0.0.1";
inline constexpr std::uint16_t default_port = 3307;
inline constexpr std::size_t max_name_size = 255;
inline constexpr std::uint64_t max_file_size = 100ULL * 1024 * 1024;
inline constexpr std::size_t chunk_size = 64 * 1024;

enum class Status : std::uint8_t {
    ok = 0,
    invalid_header = 1,
    invalid_name = 2,
    file_too_large = 3,
    storage_error = 4,
    incomplete = 5,
};

using NameSize = std::array<std::uint8_t, 2>;
using FileSize = std::array<std::uint8_t, 8>;

template<class UInt>
constexpr auto pack(UInt value)
{
    std::array<std::uint8_t, sizeof(UInt)> bytes{};
    for (auto it = bytes.rbegin(); it != bytes.rend(); ++it) {
        *it = static_cast<std::uint8_t>(value & 0xFF);
        value >>= 8;
    }
    return bytes;
}

template<class UInt>
constexpr UInt unpack(const std::array<std::uint8_t, sizeof(UInt)>& bytes)
{
    UInt value = 0;
    for (const auto byte : bytes) {
        value = static_cast<UInt>((value << 8) | byte);
    }
    return value;
}

inline bool parse_port(std::string_view text, std::uint16_t& port)
{
    if (text.empty()) {
        return false;
    }
    std::uint16_t value = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || value == 0) {
        return false;
    }
    port = value;
    return true;
}

}
