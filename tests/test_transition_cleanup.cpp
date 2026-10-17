// SPDX-License-Identifier: GPL-2.0-or-later
#include <array>
#include <cassert>
#include <cstdio>
#include "video_core/renderer_vulkan/transition_cleanup_policy.h"

int main() {
    using Vulkan::TransitionCleanup::CanRelease;
    static_assert(!CanRelease(true, true, 1, 100)); // Held CPU readback.
    static_assert(!CanRelease(false, false, 1, 100)); // In-flight GPU work.
    static_assert(!CanRelease(false, true, 100, 100)); // Current frame/reference.
    static_assert(!CanRelease(false, true, 101, 100)); // Never underflow age.
    static_assert(!CanRelease(false, true, 0, 0)); // Startup.
    static_assert(CanRelease(false, true, 99, 100));
    struct Allocation { bool held, complete; unsigned frame, mib; };
    const std::array<Allocation, 4> burst = {{{true, true, 1, 64},
                                            {false, false, 2, 32},
                                            {false, true, 100, 16},
                                            {false, true, 3, 128}}};
    unsigned released = 0;
    for (const auto& allocation : burst) {
        if (CanRelease(allocation.held, allocation.complete, allocation.frame, 100)) {
            released += allocation.mib;
        }
    }
    assert(released == 128);
    std::puts("Transition cleanup safety policy: PASS");
}
