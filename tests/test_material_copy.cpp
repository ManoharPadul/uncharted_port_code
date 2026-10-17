// SPDX-License-Identifier: GPL-2.0-or-later
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include "video_core/renderer_vulkan/material_copy_policy.h"

int main() {
    using namespace Vulkan::MaterialCopy;
    static_assert(CanDeferUpload(false, false));
    static_assert(!CanDeferUpload(false, true));
    static_assert(!CanDeferUpload(true, false));
    static_assert(!CanDeferUpload(true, true));
    static_assert(Eligible(0x2d215c3b, 1, 4, 1, 1));
    static_assert(Eligible(0x2d215c3b, 1, 4096, 1, 1));
    static_assert(!Eligible(0x6a6422a9, 64, 256, 1, 1));
    static_assert(!Eligible(0x2d215c3b, 1, 4097, 1, 1));
    static_assert(!Eligible(0x2d215c3b, 1, 0, 1, 1));
    static_assert(!Eligible(0x2d215c3b, 1, 6, 1, 1));
    static_assert(!Eligible(0x2d215c3b, 1, 16, 2, 1));
    static_assert(!Eligible(0x2d215c3b, 1, 16, 1, 2));
    std::array<unsigned, 4> source_cpu{};
    const std::array<unsigned, 4> source_gpu = {1, 2, 3, 4};
    std::array<unsigned, 6> destination_cpu = {99, 0, 0, 0, 0, 98};
    auto destination_gpu = destination_cpu;
    bool prepared = false, read = false;
    assert(Execute(16,
        [&] { source_cpu = source_gpu; prepared = true; return true; },
        [&](void* output, auto bytes) {
            assert(prepared); read = true;
            std::memcpy(output, source_cpu.data(), bytes);
            return true;
        },
        [&](const void* values, auto bytes) {
            assert(read);
            std::memcpy(destination_cpu.data() + 1, values, bytes);
            std::memcpy(destination_gpu.data() + 1, values, bytes);
            return true;
        }));
    assert(destination_cpu == destination_gpu);
    assert(destination_cpu[0] == 99 && destination_cpu[5] == 98);
    assert(destination_cpu[1] == 1 && destination_cpu[4] == 4);
    // Refusing ambiguous shadow ownership must fall back without copying stale CPU data.
    assert(!Execute(16, [] { return false; },
        [](void*, auto) { assert(false); return false; },
        [](const void*, auto) { assert(false); return true; }));
    assert(!Execute(16, [] { return true; }, [](void*, auto) { return false; },
        [](const void*, auto) { assert(false); return true; }));
    // Snapshot before publishing: overlapping copies must not read their own writes.
    std::array<unsigned, 5> overlap = {1, 2, 3, 4, 5};
    assert(Execute(16, [] { return true; },
        [&](void* out, auto bytes) { std::memcpy(out, overlap.data(), bytes); return true; },
        [&](const void* data, auto bytes) {
            std::memcpy(overlap.data() + 1, data, bytes); return true;
        }));
    assert((overlap == std::array<unsigned, 5>{1, 1, 2, 3, 4}));
    // Full-size bounded snapshot: every published word must come from the reader.
    assert(Execute(4096, [] { return true; },
        [](void* out, auto bytes) { std::memset(out, 0xa5, bytes); return true; },
        [](const void* data, auto bytes) {
            const auto* words = static_cast<const unsigned*>(data);
            assert(bytes == 4096);
            for (unsigned i = 0; i < bytes / sizeof(unsigned); ++i) {
                assert(words[i] == 0xa5a5a5a5u);
            }
            return true;
        }));
    std::puts("Material copy coherency/order policy: PASS");
}
