// SPDX-License-Identifier: GPL-2.0-or-later
// Original, opt-in diagnostic limits. This is not a rendering workaround.
#pragma once
#include <cstdint>
#include <vector>

namespace Vulkan::GpuCapture {
struct Key {
    std::uint64_t identity;
    std::uint64_t offset;
    bool image;
    bool operator==(const Key&) const = default;
};
struct Budget {
    static constexpr std::uint64_t MaxBytes = 32 * 1024 * 1024;
    static constexpr std::uint64_t MaxResource = 4 * 1024 * 1024;
    static constexpr unsigned MaxResources = 32;
    // Earlier vertex draws must not consume every record before a later gun
    // material binds its sampled images. Total byte/resource bounds stay intact.
    static constexpr unsigned MaxBuffers = 8;
    std::uint64_t bytes = 0;
    std::vector<Key> keys;
    bool Admit(Key key, std::uint64_t size) {
        if (!size || size > MaxResource || size > MaxBytes - bytes ||
            keys.size() >= MaxResources) return false;
        for (const auto& old : keys) if (key == old) return false;
        if (!key.image) {
            unsigned buffers = 0;
            for (const auto& old : keys) buffers += !old.image;
            if (buffers >= MaxBuffers) return false;
        }
        keys.push_back(key);
        bytes += size;
        return true;
    }
};
constexpr std::uint64_t PackedImageBytes(unsigned width, unsigned height,
                                         unsigned block_width, unsigned block_height,
                                         unsigned block_bytes) {
    if (!width || !height || !block_width || !block_height || !block_bytes) return 0;
    const auto x = (std::uint64_t(width) + block_width - 1) / block_width;
    const auto y = (std::uint64_t(height) + block_height - 1) / block_height;
    if (x > Budget::MaxResource / block_bytes || y > Budget::MaxResource / (x * block_bytes))
        return 0;
    return x * y * block_bytes;
}
} // namespace Vulkan::GpuCapture
