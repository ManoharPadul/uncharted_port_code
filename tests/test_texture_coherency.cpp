// SPDX-License-Identifier: GPL-2.0-or-later
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include "common/uncharted_title.h"
#include "video_core/texture_cache/coherency_policy.h"
#include "video_core/texture_cache/types.h"

int main() {
    using namespace VideoCore;
    using namespace VideoCore::Coherency;
    static_assert(GpuWriteOverlapsImage(0x10000, 0x4000, 0x11000, 16)); // interior mip
    static_assert(GpuWriteOverlapsImage(0x11000, 0x1000, 0x10000, 0x4000)); // contained alias
    static_assert(GpuWriteOverlapsImage(0x10000, 0x4000, 0x10000, 16)); // original base case
    static_assert(!GpuWriteOverlapsImage(0x10000, 0x1000, 0x11000, 16)); // adjacent end
    static_assert(!GpuWriteOverlapsImage(0x11000, 0x1000, 0x10000, 0x1000));
    static_assert(!GpuWriteOverlapsImage(0x10000, 32, 0x10040, 16)); // same page, no overlap
    static_assert(!GpuWriteOverlapsImage(0x10000, 0, 0x10000, 16));
    static_assert(!GpuWriteOverlapsImage(0x10000, 16, 0x10000, 0));
    static_assert(GpuWriteOverlapsImage(UINT64_MAX - 31, 31, UINT64_MAX - 15, 8));
    static_assert(!GpuWriteOverlapsImage(UINT64_MAX - 31, 31, 0, 16));
    // More mips cannot compensate for missing layers (the old comparison was lexicographic).
    static_assert(!SubresourceExtent{5, 1}.CanContain({2, 6}));
    static_assert(!SubresourceExtent{1, 6}.CanContain({2, 1}));
    static_assert(SubresourceExtent{5, 6}.CanContain({2, 6}));
    static_assert(SubresourceExtent{1, 1}.CanContain({1, 1}));
    static_assert(CpuAuthoritative(false, false));
    static_assert(!CpuAuthoritative(true, false));
    static_assert(!CpuAuthoritative(false, true));
    static_assert(!CpuAuthoritative(true, true));
    static_assert(CanEvictImage(false, false, true, false));
    static_assert(!CanEvictImage(true, false, false, true));
    static_assert(!CanEvictImage(true, true, true, true));
    static_assert(!CanEvictImage(true, true, false, false));
    static_assert(CanEvictImage(true, true, false, true));
    std::array<unsigned char, 4096> guest{};
    const auto first_upload = GuestHash(guest.data(), guest.size());
    assert(KeepGpuMip(true, false, first_upload, GuestHash(guest.data(), guest.size())));
    // GPU-buffer writes leave CPU hash bytes unchanged. The alias notification must
    // override the hash-based keep decision instead of preserving an old black image.
    const bool interior_gpu_write = GpuWriteOverlapsImage(0x10000, 4096, 0x10800, 64);
    assert(!KeepGpuMip(true, interior_gpu_write, first_upload,
                       GuestHash(guest.data(), guest.size())));
    // A CPU change beyond the initial 8x8 pixels must be noticed by both dirty checks.
    guest[3500] = 1;
    const auto changed = GuestHash(guest.data(), guest.size());
    assert(changed != first_upload);
    assert(!KeepGpuMip(true, false, first_upload, changed));
    assert(!KeepGpuMip(false, false, changed, changed));
    assert(!KeepGpuMip(true, true, changed, changed));
    static_assert(!TrackMipHash(false, false, 8 * 1024 * 1024, false, false, false));
    static_assert(TrackMipHash(false, false, 65536, false, false, false));
    static_assert(TrackMipHash(false, false, 8 * 1024 * 1024, true, false, false));
    static_assert(TrackMipHash(false, false, 8 * 1024 * 1024, false, true, false));
    static_assert(TrackMipHash(false, false, 8 * 1024 * 1024, false, false, true));
    static_assert(TrackMipHash(true, false, 8 * 1024 * 1024, false, false, false));
    const auto profile = [](const char* title, const char* executable, int game) {
#ifdef _WIN32
        _putenv_s("UNCHARTED_TITLE_ID", title);
        _putenv_s("UNCHARTED_EXEC_PATH", executable);
#else
        setenv("UNCHARTED_TITLE_ID", title, 1);
        setenv("UNCHARTED_EXEC_PATH", executable, 1);
#endif
        using namespace Common::Uncharted;
        assert(IsUncharted1ExecutableSelected() == (game == 1));
        assert(IsUncharted2ExecutableSelected() == (game == 2));
        assert(IsUncharted3ExecutableSelected() == (game == 3));
    };
    for (const char* title : {"CUSA02320", "CUSA02343", "CUSA02344"}) {
        profile(title, "/app0/eboot.bin", 1);
        profile(title, "/app0/big2-ps4_Shipping.elf", 2);
        profile(title, "/app0/big3-ps4_Shipping.elf", 3);
    }
    profile("CUSA03280", "/app0/eboot.bin", 1);
    profile("CUSA03281", "/app0/eboot.bin", 2);
    profile("CUSA03282", "/app0/eboot.bin", 3);
    profile("CUSA00000", "/app0/eboot.bin", 0);
    std::puts("Texture coherency policies: PASS");
}
