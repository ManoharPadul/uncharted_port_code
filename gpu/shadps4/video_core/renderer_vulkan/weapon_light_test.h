// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <span>

namespace Vulkan::WeaponLightTest {
// Diagnostic contract from frame_1792312804: the pistol's b0c866cd
// flat buffer has 208 words. Words 86..88 feed an additive RGB term.
// Never infer that a similarly-sized unrelated material has this layout.
inline bool SuppressInvalidContribution(bool u3_fragment, std::uint64_t shader,
                                         std::span<const std::uint32_t> source,
                                         std::span<std::uint32_t> output) {
    if (!u3_fragment || shader != 0xb0c866cdULL || source.size() != 208 ||
        output.size() < source.size()) return false;
    bool invalid = false;
    for (unsigned i = 86; i != 89; ++i)
        invalid |= (source[i] & 0x7f800000U) == 0x7f800000U;
    if (!invalid) return false;
    std::copy(source.begin(), source.end(), output.begin());
    // A broken colour is not a license to invent a replacement light. Suppress
    // that complete contribution; retain all other lighting, descriptors and UVs.
    std::fill(output.begin() + 86, output.begin() + 89, 0U);
    return true;
}
} // namespace Vulkan::WeaponLightTest
