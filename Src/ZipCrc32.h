#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// Callers initialize the running ZIP CRC to all ones and invert it after the last block.
inline uint32_t UpdateZipCrc32(uint32_t crc, const unsigned char* bytes, std::size_t count) noexcept {
    static constexpr auto table = [] {
        std::array<uint32_t, 256> values{};
        for (uint32_t index = 0; index < values.size(); ++index) {
            uint32_t value = index;
            for (int bit = 0; bit < 8; ++bit)
                value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0);
            values[index] = value;
        }
        return values;
    }();
    for (std::size_t index = 0; index < count; ++index)
        crc = table[(crc ^ bytes[index]) & 0xff] ^ (crc >> 8);
    return crc;
}
