// SPDX-License-Identifier: GPL-2.0-or-later
#include <array>
#include <cassert>
#include <cstdio>
#include "video_core/buffer_cache/readback_policy.h"
#include "video_core/buffer_cache/range_set.h"

struct Shadow {
    std::uint64_t start;
    std::vector<std::uint8_t> bytes;
};

int main() {
    using namespace VideoCore::ReadbackPolicy;
    const auto narrow = SelectFaultWindow(0x83070, 48, 0x80000, 0x100000, true);
    const auto wide = SelectFaultWindow(0x83070, 48, 0x80000, 0x100000, false);
    assert(narrow.address == 0x83070 && narrow.size == 48);
    assert(wide.address == 0x80000 && wide.size == 512 * 1024);
    assert(SelectFaultWindow(0x7fff8, 16, 0x80000, 0x100000, true).size == 8);
    assert(SelectFaultWindow(0x17fff8, 16, 0x80000, 0x100000, true).size == 8);
    assert(!SelectFaultWindow(UINT64_MAX - 4, 16, 0x80000, 0x100000, true).size);
    assert(!SelectFaultWindow(0x17ffff, 1, UINT64_MAX - 4, 16, false).size);
    // Reproduce the U3 SRT case: exact ownership survives but the coarse page
    // filter emits nothing. An exact request must still copy its 48 bytes.
    constexpr std::uint64_t table = 0x1101f93070ULL;
    unsigned page_queries = 0, owner_queries = 0;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> spans;
    const auto empty_pages = [&](auto, auto, auto&&) { ++page_queries; };
    const auto owned = [&](std::uint64_t at, std::uint64_t size, auto&& emit) {
        ++owner_queries;
        const auto begin = std::max(at, table - 16);
        const auto end = std::min(at + size, table + 80);
        if (begin < end) emit(begin, end);
    };
    const auto emit = [&](auto begin, auto end) { spans.emplace_back(begin, end); };
    ForEachDownloadSpan(true, table, 48, empty_pages, owned, emit);
    assert(page_queries == 0 && owner_queries == 1 && spans.size() == 1);
    assert(spans[0].first == table && spans[0].second == table + 48);
    // Ordinary fault-driven readback retains the existing coarse-page policy.
    spans.clear();
    ForEachDownloadSpan(false, table, 48, empty_pages, owned, emit);
    assert(page_queries == 1 && owner_queries == 1 && spans.empty());
    const auto dirty_page = [&](auto, auto, auto&& fn) {
        ++page_queries;
        fn(table & ~std::uint64_t{4095}, std::uint64_t{4096});
    };
    ForEachDownloadSpan(false, table, 48, dirty_page, owned, emit);
    assert(page_queries == 2 && owner_queries == 2 && spans.size() == 1);
    assert(spans[0].first == table - 16 && spans[0].second == table + 80);
    // Exercise the renderer's real interval set, including adjacent ownership.
    VideoCore::RangeSet exact_ranges;
    exact_ranges.Add(table - 16, 96);
    spans.clear();
    exact_ranges.ForEachInRange(table, 48, emit);
    for (auto [begin, end] : spans) exact_ranges.Subtract(begin, end - begin);
    assert(!exact_ranges.Intersects(table, 48));
    assert(exact_ranges.Intersects(table - 16, 16));
    assert(exact_ranges.Intersects(table + 48, 32));

    std::array<std::uint8_t, 256> guest{};
    const auto base = reinterpret_cast<std::uintptr_t>(guest.data());
    Shadow snapshot{base, {guest.begin(), guest.end()}};
    guest[4] = 7; guest[5] = 9;
    guest[130] = 11;
    std::array<std::uint8_t, 64> downloaded;
    downloaded.fill(0xff);
    unsigned runs = 0;
    ForEachGuestRun(snapshot, base, base + 64,
        [&](std::uint64_t at, std::span<const std::uint8_t> bytes) {
            ++runs;
            assert(at == base + 4 && bytes.size() == 2);
            std::copy(bytes.begin(), bytes.end(), downloaded.begin() + (at - base));
        });
    assert(runs == 1 && downloaded[4] == 7 && downloaded[5] == 9);
    assert(downloaded[3] == 0xff && downloaded[6] == 0xff);
    std::vector<Shadow> retained;
    RetainOutside(snapshot, base, base + 64, retained);
    assert(retained.size() == 1 && retained[0].start == base + 64);
    assert(retained[0].bytes.size() == 192 && retained[0].bytes[66] == 0);
    runs = 0;
    ForEachGuestRun(retained[0], base + 128, base + 192,
        [&](std::uint64_t at, std::span<const std::uint8_t> bytes) {
            ++runs;
            assert(at == base + 130 && bytes.size() == 1 && bytes[0] == 11);
        });
    assert(runs == 1);
    retained.clear();
    RetainOutside(snapshot, base + 64, base + 128, retained);
    assert(retained.size() == 2 && retained[0].bytes.size() == 64);
    assert(retained[1].start == base + 128 && retained[1].bytes.size() == 128);
    retained.clear();
    RetainOutside(snapshot, base, base + 256, retained);
    assert(retained.empty());
    RetainOutside(snapshot, base + 256, base + 300, retained);
    assert(retained.size() == 1 && retained[0].bytes == snapshot.bytes);
    puts("Partial readback ownership checks passed");
}
