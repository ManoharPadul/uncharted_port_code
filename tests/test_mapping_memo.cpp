// Original CPU-only memo/reference comparison. Not a game-FPS benchmark.
#include <cassert>
#include <chrono>
#include <cstdio>
#include <boost/icl/interval_set.hpp>
#include "video_core/renderer_vulkan/mapping_memo.h"

int main() {
    using namespace Vulkan;
    using Range = boost::icl::interval_set<std::uint64_t>;
    MappingMemo memo;
    Range maps;
    std::uint64_t generation = 0;
    const auto change = [&](std::uint64_t begin, std::uint64_t end, bool insert) {
        ++generation;
        assert(!memo.Contains(1, generation, begin, 16));
        if (insert) maps += Range::interval_type::right_open(begin, end);
        else maps -= Range::interval_type::right_open(begin, end);
        ++generation;
    };
    const auto query = [&](std::uint64_t begin, std::uint64_t bytes) {
        const bool expected = bytes && bytes <= UINT64_MAX - begin &&
            boost::icl::contains(maps, Range::interval_type::right_open(begin, begin + bytes));
        const bool hit = memo.Contains(1, generation, begin, bytes);
        assert(!hit || expected);
        if (!hit && expected) memo.Remember(1, generation, begin, bytes);
        return expected;
    };
    change(0x10000, 0x11000, true);
    assert(query(0x10000, 64));
    assert(memo.Contains(1, generation, 0x10008, 16));
    assert(!memo.Contains(2, generation, 0x10000, 64)); // Recreated owner cannot reuse entries.
    assert(!query(0x10ff0, 32));
    assert(!query(UINT64_MAX - 8, 16));
    assert(!query(0x10000, 0));
    change(0x10020, 0x10030, false);
    assert(!memo.Contains(1, generation, 0x10000, 64));
    assert(!query(0x10000, 64));
    assert(query(0x10000, 32));
    assert(query(0x10030, 16));
    change(0x10020, 0x10030, true);
    assert(query(0x10000, 64));
    for (unsigned n = 0; n < 4000; ++n)
        change(0x100000 + n * 8192ull, 0x101000 + n * 8192ull, true);
    for (unsigned n = 0; n < 20000; ++n) {
        const auto address = 0x100000 + (n % 4000) * 8192ull + (n % 64);
        assert(query(address, 64));
        assert(!query(address + 4090, 64));
    }
    memo = {};
    constexpr unsigned repeats = 200000;
    constexpr std::uint64_t address = 0x100000, bytes = 64;
    memo.Remember(1, generation, address, bytes);
    unsigned slow_result = 0, fast_result = 0;
    volatile std::uint64_t query_address = address; // Keep both measured loops observable.
    const auto start = std::chrono::steady_clock::now();
    for (unsigned n = 0; n < repeats; ++n) {
        const std::uint64_t at = query_address;
        slow_result += boost::icl::contains(maps, Range::interval_type::right_open(at, at + bytes));
    }
    const auto mid = std::chrono::steady_clock::now();
    for (unsigned n = 0; n < repeats; ++n)
        fast_result += memo.Contains(1, generation, query_address, bytes);
    const auto end = std::chrono::steady_clock::now();
    assert(slow_result == repeats && fast_result == repeats);
    std::printf("Mapping memo: bounds/holes/generation/owner/reference checks PASS; synthetic lookup %.3f vs %.3f ms (not FPS)\n",
                std::chrono::duration<double, std::milli>(mid - start).count(),
                std::chrono::duration<double, std::milli>(end - mid).count());
}
