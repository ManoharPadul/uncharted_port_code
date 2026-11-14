// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace VideoCore::ReadbackPolicy {

struct FaultWindow { std::uint64_t address = 0, size = 0; };
constexpr FaultWindow SelectFaultWindow(std::uint64_t address, std::uint64_t size,
                                        std::uint64_t arena, std::uint64_t arena_size,
                                        bool narrow) {
    constexpr auto max = UINT64_MAX;
    if (!size || size > max - address || !arena_size || arena_size > max - arena)
        return {};
    const auto arena_end = arena + arena_size;
    constexpr std::uint64_t width = 512 * 1024;
    const auto begin = std::max(arena, narrow ? address : address & ~(width - 1));
    if (begin >= arena_end) return {};
    const auto end = std::min(arena_end, narrow ? address + size :
        std::max(address + size, begin + std::min(width, arena_end - begin)));
    return end > begin ? FaultWindow{begin, end - begin} : FaultWindow{};
}

// Exact consumers (SRT/material tables) use byte ownership, not the coarser
// page-fault/protection state. A page can be writable or have its bit cleared
// while authoritative GPU ranges still remain on it.
template <typename Pages, typename Owned, typename Emit>
void ForEachDownloadSpan(bool exact, std::uint64_t address, std::uint64_t size,
                         Pages&& pages, Owned&& owned, Emit&& emit) {
    if (exact) {
        owned(address, size, emit);
    } else {
        pages(address, size, [&](auto begin, auto length) { owned(begin, length, emit); });
    }
}

// Report contiguous CPU changes only inside the bytes actually downloaded.
// Comparing with the original snapshot keeps the existing byte ownership rule.
template <typename Shadow, typename Fn>
void ForEachGuestRun(const Shadow& shadow, std::uint64_t begin, std::uint64_t end, Fn&& fn) {
    const auto first = std::max(begin, shadow.start);
    const auto last = std::min(end, shadow.start + shadow.bytes.size());
    if (first >= last) return;
    const auto* guest = reinterpret_cast<const std::uint8_t*>(shadow.start);
    auto i = first - shadow.start;
    const auto stop = last - shadow.start;
    while (i < stop) {
        if (guest[i] == shadow.bytes[i]) { ++i; continue; }
        const auto start = i++;
        while (i < stop && guest[i] != shadow.bytes[i]) ++i;
        fn(shadow.start + start, std::span{guest + start, std::size_t(i - start)});
    }
}

// Keep snapshots for neighbouring GPU bytes after a partial-page publication.
template <typename Shadow>
void RetainOutside(const Shadow& shadow, std::uint64_t begin, std::uint64_t end,
                   std::vector<Shadow>& retained) {
    const auto first = std::max(begin, shadow.start);
    const auto last = std::min(end, shadow.start + shadow.bytes.size());
    if (first >= last) { retained.push_back(shadow); return; }
    if (first > shadow.start)
        retained.push_back({shadow.start,
                            {shadow.bytes.begin(), shadow.bytes.begin() + (first - shadow.start)}});
    const auto shadow_end = shadow.start + shadow.bytes.size();
    if (last < shadow_end)
        retained.push_back({last,
                            {shadow.bytes.begin() + (last - shadow.start), shadow.bytes.end()}});
}

} // namespace VideoCore::ReadbackPolicy
