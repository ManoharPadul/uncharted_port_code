// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <array>

namespace Vulkan::MaterialCopy {
constexpr bool CanDeferUpload(bool source_gpu_owned, bool destination_gpu_owned) {
    // A later binding can upload CPU-owned bytes; GPU-owned destinations need
    // ordered publication so neighbouring writes/shadows are not discarded.
    return !source_gpu_owned && !destination_gpu_owned;
}
constexpr bool Eligible(std::uint64_t hash, std::uint64_t group_size,
                         std::uint64_t bytes, unsigned dim_y, unsigned dim_z) {
    // Never apply early CPU execution to U2's 64-wide animation copy or depth surfaces.
    return hash == 0x2d215c3b && group_size == 1 && bytes != 0 && bytes <= 4096 &&
           bytes % 4 == 0 && dim_y == 1 && dim_z == 1;
}

template <typename Prepare, typename Read, typename Publish>
bool Execute(std::uint64_t bytes, Prepare&& prepare, Read&& read, Publish&& publish) {
    if (!bytes || bytes > 4096 || bytes % 4 || !prepare()) {
        return false;
    }
    // A snapshot also makes source/destination overlap well-defined.
    // Bounded stack storage avoids a heap allocation for every tiny dispatch.
    // Only the initialized byte range is ever read or published.
    std::array<std::uint32_t, 4096 / sizeof(std::uint32_t)> values;
    if (!read(values.data(), bytes)) {
        return false;
    }
    return publish(values.data(), bytes);
}
} // namespace Vulkan::MaterialCopy
