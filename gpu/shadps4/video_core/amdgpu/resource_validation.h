// SPDX-License-Identifier: GPL-2.0-or-later
// Adapted from bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port (bd3a22f).
#pragma once
#include "video_core/amdgpu/resource.h"

namespace AmdGpu {
constexpr bool IsLinearDwordCopyBuffer(const Buffer& buffer, bool source) {
    return buffer.type == 0 && buffer.base_address != 0 && buffer.base_address % 4 == 0 &&
           buffer.stride == 4 && buffer.data_format == u32(DataFormat::Format32) &&
           !buffer.swizzle_enable && !buffer.add_tid_enable &&
           (!source || buffer.dst_sel_x == 4);
}

constexpr bool IsLinearDwordCopyDispatch(u64 group_size, u32 threads_x, u32 dim_y, u32 dim_z) {
    return dim_y == 1 && dim_z == 1 &&
           (group_size == 1 || (group_size == 64 && threads_x == 64));
}

constexpr bool RejectBufferBinding(u64 hash, u64 address, u32 records, u32 stride,
                                    u64 mapped_size) {
    // Widen before multiplying: a malformed descriptor must not wrap to a tiny size.
    const u64 declared_size = stride ? u64(stride) * records : records;
    if (!address || !declared_size) return false; // existing unbound path
    if (mapped_size == 0 || mapped_size >= (1ULL << 30) ||
        (mapped_size != declared_size && records < 0xFFFF0000u)) return true;
    const bool treasure = hash == 0x8f067540 || hash == 0x7d7e7206;
    return treasure && ((address & 3) || stride >= 8192 || declared_size > (64ULL << 20));
}

constexpr bool PlausibleTextureLayout(const Image& image) {
    if ((image.type & 8u) == 0 || image.tiling_index > 26 || image.last_level < image.base_level)
        return false;
    for (u32 swizzle : {u32(image.dst_sel_x), u32(image.dst_sel_y),
                        u32(image.dst_sel_z), u32(image.dst_sel_w)}) {
        if (swizzle == 2 || swizzle == 3) return false;
    }
    return true;
}

constexpr bool PlausibleTextureFootprint(u64 size, u64 mapped_size) {
    return size != 0 && size < (1ULL << 30) && mapped_size == size;
}

constexpr bool IsUsableBufferFormat(DataFormat data, NumberFormat number) {
    using DF = DataFormat;
    using NF = NumberFormat;
    switch (data) {
    case DF::Format8: case DF::Format8_8: case DF::Format8_8_8_8:
    case DF::Format16: case DF::Format16_16: case DF::Format16_16_16_16:
    case DF::Format10_11_11: case DF::Format2_10_10_10:
    case DF::Format32: case DF::Format32_32: case DF::Format32_32_32:
    case DF::Format32_32_32_32: break;
    default: return false;
    }
    const bool full32 = data == DF::Format32 || data == DF::Format32_32 ||
                        data == DF::Format32_32_32 || data == DF::Format32_32_32_32;
    if (full32 && number != NF::Uint && number != NF::Sint && number != NF::Float)
        return false;
    switch (number) {
    case NF::Unorm: case NF::Snorm: case NF::Uscaled: case NF::Sscaled:
    case NF::Uint: case NF::Sint: case NF::Float: break;
    default: return false;
    }
    const bool packed_float = data == DF::Format10_11_11;
    const bool packed_integer = data == DF::Format8 || data == DF::Format8_8 ||
                                data == DF::Format8_8_8_8 || data == DF::Format2_10_10_10;
    return packed_float ? number == NF::Float : !(packed_integer && number == NF::Float);
}
}
