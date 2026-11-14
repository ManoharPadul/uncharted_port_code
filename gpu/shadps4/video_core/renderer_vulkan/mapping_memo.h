// SPDX-License-Identifier: GPL-2.0-or-later
// Original positive-query memo. It never grants access across an unverified boundary.
#pragma once
#include <array>
#include <cstdint>

namespace Vulkan {
class MappingMemo {
    struct Entry { std::uint64_t owner = 0, generation = 0, begin = 0, bytes = 0; };
    static constexpr unsigned Sets = 64, Ways = 2;
    std::array<std::array<Entry, Ways>, Sets> entries{};
    std::array<unsigned char, Sets> next{};
    static unsigned Set(std::uint64_t address) {
        return unsigned((address >> 6) ^ (address >> 17)) & (Sets - 1);
    }
public:
    bool Contains(std::uint64_t owner, std::uint64_t generation,
                   std::uint64_t address, std::uint64_t bytes) const {
        if (!owner || !bytes || (generation & 1)) return false;
        for (const auto& entry : entries[Set(address)]) {
            if (entry.owner == owner && entry.generation == generation &&
                address >= entry.begin && address - entry.begin <= entry.bytes &&
                bytes <= entry.bytes - (address - entry.begin)) return true;
        }
        return false;
    }
    void Remember(std::uint64_t owner, std::uint64_t generation,
                    std::uint64_t address, std::uint64_t bytes) {
        if (!owner || !bytes || (generation & 1) || bytes > UINT64_MAX - address) return;
        const unsigned set = Set(address);
        const auto way = next[set]++ % Ways;
        entries[set][way] = {owner, generation, address, bytes};
    }
};
} // namespace Vulkan
