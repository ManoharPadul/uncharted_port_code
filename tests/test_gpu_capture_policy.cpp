// Original bounded-capture policy tests; no GPU or game required.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include "video_core/renderer_vulkan/gpu_capture_policy.h"

int main() {
    using namespace Vulkan::GpuCapture;
    static_assert(PackedImageBytes(512, 512, 4, 4, 8) == 131072); // BC1
    static_assert(PackedImageBytes(7, 7, 4, 4, 8) == 32); // Partial edge blocks.
    static_assert(PackedImageBytes(1, 1, 4, 4, 16) == 16); // Small BC5 mip.
    static_assert(PackedImageBytes(128, 64, 1, 1, 4) == 32768);
    static_assert(PackedImageBytes(0, 1, 4, 4, 8) == 0);
    static_assert(PackedImageBytes(1, 1, 0, 4, 8) == 0);
    static_assert(PackedImageBytes(UINT32_MAX, UINT32_MAX, 1, 1, 16) == 0);
    Budget budget;
    assert(!budget.Admit({1, 0, true}, 0));
    assert(!budget.Admit({1, 0, true}, Budget::MaxResource + 1));
    assert(budget.Admit({1, 0, true}, 32));
    assert(!budget.Admit({1, 0, true}, 32)); // No duplicate downloads.
    assert(budget.Admit({1, 1, true}, 32)); // Different mip.
    assert(budget.Admit({1, 0, false}, 32)); // Buffer and image aliases are distinct.
    assert(budget.bytes == 96);
    budget = {};
    for (unsigned i = 0; i < 8; ++i)
        assert(budget.Admit({i, 0, true}, Budget::MaxResource));
    assert(budget.bytes == Budget::MaxBytes);
    assert(!budget.Admit({9, 0, true}, 1));
    budget = {};
    for (unsigned i = 0; i < Budget::MaxBuffers; ++i)
        assert(budget.Admit({i, 0, false}, 16));
    assert(!budget.Admit({100, 0, false}, 16));
    for (unsigned i = Budget::MaxBuffers; i < Budget::MaxResources; ++i)
        assert(budget.Admit({i, 0, true}, 16));
    assert(budget.keys.size() == Budget::MaxResources);
    assert(!budget.Admit({100, 0, true}, 16));
    std::puts("GPU capture policy: block edges, overflow bounds, dedup and byte/count limits PASS");
}
