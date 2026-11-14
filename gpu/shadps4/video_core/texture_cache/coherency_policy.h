// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <xxhash.h>

namespace VideoCore::Coherency {

constexpr bool GpuWriteOverlapsImage(std::uint64_t image_address, std::uint64_t image_size,
                                     std::uint64_t write_address, std::uint64_t write_size) {
    if (!image_size || !write_size) {
        return false;
    }
    // Subtraction avoids wrapping an exclusive end address. A page match alone is
    // insufficient: unrelated material constants can share a page with a texture.
    return image_address <= write_address ? write_address - image_address < image_size
                                          : image_address - write_address < write_size;
}

constexpr bool ShouldInvalidateGpuWrite(std::uint64_t image_address, std::uint64_t image_size,
                                       std::uint64_t write_address, std::uint64_t max_size,
                                       bool whole_range = false) {
    // A writable descriptor describes capacity, not the shader's actual write extent.
    // Only known exact writes may invalidate aliases away from the binding base.
    return whole_range ? GpuWriteOverlapsImage(image_address, image_size, write_address, max_size)
                       : image_size && max_size && image_address == write_address;
}

inline std::uint64_t GuestHash(const void* bytes, std::size_t size) {
    return XXH3_64bits(bytes, size);
}

constexpr bool CpuAuthoritative(bool gpu_modified, bool gpu_dirty) {
    return !gpu_modified && !gpu_dirty;
}

constexpr bool CanEvictImage(bool gpu_modified, bool safe_to_download, bool tiled,
                             bool pressured) {
    return !gpu_modified || (safe_to_download && !tiled && pressured);
}

constexpr bool KeepGpuMip(bool gpu_modified, bool gpu_dirty,
                          std::uint64_t previous, std::uint64_t current) {
    return gpu_modified && !gpu_dirty && previous == current;
}

constexpr bool CheckMaybeCpuHash(bool maybe_cpu_dirty, bool cpu_dirty, bool gpu_dirty) {
    // CPU bytes cannot prove that a GPU buffer-to-image alias is current.
    return maybe_cpu_dirty && !cpu_dirty && !gpu_dirty;
}

constexpr bool TrackMipHash(bool gpu_modified, bool gpu_dirty, std::size_t size,
                            bool storage, bool render_target, bool depth_target) {
    return (gpu_modified && !gpu_dirty) || size <= 64 * 1024 || storage || render_target ||
           depth_target;
}

} // namespace VideoCore::Coherency
