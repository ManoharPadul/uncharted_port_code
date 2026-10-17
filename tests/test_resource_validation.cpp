// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include "video_core/amdgpu/resource_validation.h"

int main() {
#ifdef _WIN32
    _set_error_mode(_OUT_TO_STDERR);
#endif
    using namespace AmdGpu;
    constexpr u64 M = 1ULL << 20;
    Buffer linear{};
    linear.base_address = 0x1000000000;
    linear.stride = 4;
    linear.data_format = u32(DataFormat::Format32);
    linear.dst_sel_x = 4;
    assert(IsLinearDwordCopyBuffer(linear, true));
    assert(IsLinearDwordCopyBuffer(linear, false));
    for (u32 component : {0u, 1u, 5u, 6u, 7u}) {
        auto b = linear; b.dst_sel_x = component;
        assert(!IsLinearDwordCopyBuffer(b, true));
        assert(IsLinearDwordCopyBuffer(b, false)); // Store descriptor has no load swizzle.
    }
    { auto b = linear; b.swizzle_enable = 1; assert(!IsLinearDwordCopyBuffer(b, true)); }
    { auto b = linear; b.add_tid_enable = 1; assert(!IsLinearDwordCopyBuffer(b, false)); }
    { auto b = linear; b.data_format = u32(DataFormat::Format8_8_8_8);
      assert(!IsLinearDwordCopyBuffer(b, true)); }
    { auto b = linear; b.base_address += 1; assert(!IsLinearDwordCopyBuffer(b, true)); }
    { auto b = linear; b.stride = 16; assert(!IsLinearDwordCopyBuffer(b, true)); }
    { auto b = linear; b.type = 2; assert(!IsLinearDwordCopyBuffer(b, true)); }
    static_assert(IsLinearDwordCopyDispatch(1, 1, 1, 1));
    static_assert(IsLinearDwordCopyDispatch(64, 64, 1, 1));
    static_assert(!IsLinearDwordCopyDispatch(64, 32, 1, 1));
    static_assert(!IsLinearDwordCopyDispatch(64, 64, 2, 1));
    static_assert(!IsLinearDwordCopyDispatch(1, 1, 1, 2));
    static_assert(!RejectBufferBinding(0x8f067540, 0x1000000000, 1024, 4, 4096));
    static_assert(RejectBufferBinding(0x8f067540, 0x1000000001, 1024, 4, 4096));
    static_assert(RejectBufferBinding(0x7d7e7206, 0x1000000000, 1, 8192, 8192));
    static_assert(!RejectBufferBinding(0x8f067540, 0x1000000000, 64 * M / 4, 4, 64 * M));
    static_assert(RejectBufferBinding(0x8f067540, 0x1000000000, 64 * M / 4 + 1, 4, 64 * M + 4));
    static_assert(RejectBufferBinding(1, 0x1000000000, 2048, 4, 4096));
    static_assert(!RejectBufferBinding(1, 0x1000000000, 0xffffffff, 0, 4096));
    static_assert(RejectBufferBinding(1, 0x1000000000, 0xffffffff, 0, 0));
    static_assert(RejectBufferBinding(1, 0x1000000000, 1u << 30, 0, 1u << 30));
    static_assert(RejectBufferBinding(0x8f067540, 0x1000000000, 0x40000001, 4, 4));
    static_assert(!RejectBufferBinding(1, 0, 0, 0, 0));
    static_assert(!RejectBufferBinding(1, 0x1000000001, 1, 8192, 8192)); // scope stays narrow
    static_assert(PlausibleTextureFootprint(4096, 4096));
    static_assert(!PlausibleTextureFootprint(4096, 2048));
    static_assert(!PlausibleTextureFootprint(1ULL << 30, 1ULL << 30));
    static_assert(!PlausibleTextureFootprint(0, 0));

    auto image = Image::Null(false);
    assert(PlausibleTextureLayout(image));
    image.tiling_index = 27;
    assert(!PlausibleTextureLayout(image));
    image = Image::Null(false);
    image.base_level = 2;
    image.last_level = 1;
    assert(!PlausibleTextureLayout(image));
    image = Image::Null(false);
    image.dst_sel_x = 3;
    assert(!PlausibleTextureLayout(image));
    image = Image::Null(false);
    image.dst_sel_y = 2;
    assert(!PlausibleTextureLayout(image));

    using DF = DataFormat;
    using NF = NumberFormat;
    static_assert(IsUsableBufferFormat(DF::Format16, NF::Float));
    static_assert(IsUsableBufferFormat(DF::Format8_8_8_8, NF::Unorm));
    static_assert(IsUsableBufferFormat(DF::Format10_11_11, NF::Float));
    static_assert(IsUsableBufferFormat(DF::Format32_32, NF::Uint));
    static_assert(!IsUsableBufferFormat(DF::Format32_32, NF::Unorm));
    static_assert(!IsUsableBufferFormat(DF::Format8_8, NF::Float));
    static_assert(!IsUsableBufferFormat(DF::Format10_11_11, NF::Sint));
    static_assert(!IsUsableBufferFormat(DF(15), NF::Float));
    static_assert(!IsUsableBufferFormat(DF::FormatInvalid, NF::Float));
    std::puts("Resource validation: PASS (treasure bounds, overflow, mappings, formats, texture layout)");
}
