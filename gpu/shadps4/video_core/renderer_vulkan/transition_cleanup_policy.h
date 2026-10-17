// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace Vulkan::TransitionCleanup {

// Completion is necessary, but not sufficient: held CPU readback allocations and
// allocations used in the current frame must survive a transition trim too.
constexpr bool CanRelease(bool held, bool completed, std::uint64_t last_frame,
                           std::uint64_t current_frame) {
    return !held && completed && last_frame < current_frame;
}

} // namespace Vulkan::TransitionCleanup
