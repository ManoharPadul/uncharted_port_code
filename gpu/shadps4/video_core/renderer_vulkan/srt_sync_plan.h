// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cstring>
#include <limits>
#include <span>
#include <vector>
#include <Zydis/Zydis.h>
#include "common/types.h"

namespace Vulkan::SrtSync {

// Deliberately accepts only the static grammar emitted by GenerateSrtProgram.
// In particular, computed offsets are NOT approximated with a guessed window.
inline constexpr u32 MaxTableBytes = 64 * 1024;
inline constexpr size_t MaxWalkerBytes = 1024 * 1024;
struct Range { u32 offset, size; };
struct Node {
    s32 parent;
    u32 pointer_offset;
    u32 extent = 0;
    std::vector<Range> reads;
};
struct Plan {
    bool valid = false;
    std::vector<Node> nodes;
};

inline bool CheckedRange(VAddr base, u64 offset, u64 size, VAddr& address) {
    constexpr u64 limit = std::numeric_limits<VAddr>::max();
    if (!size || offset > limit - base) return false;
    address = base + offset;
    return size <= limit - address;
}

inline Plan Decode(std::span<const u8> code, u32 flat_dwords) {
    Plan plan;
    if (code.empty() || code.size() > MaxWalkerBytes || flat_dwords < 16 ||
        flat_dwords > MaxTableBytes / 4) return plan;
    ZydisDecoder decoder;
    ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LONG_64, ZYDIS_STACK_WIDTH_64);
    std::vector<s32> saved;
    s32 current = -1;
    bool pushed = false, loaded = false;
    unsigned mask_step = 0;
    size_t position = 0;
    const auto add_read = [&](s32 node, u32 offset, u32 size) {
        auto& n = plan.nodes[node];
        n.extent = std::max(n.extent, offset + size);
        n.reads.push_back({offset, size});
    };
    while (position < code.size()) {
        ZydisDecodedInstruction inst{};
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT]{};
        if (!ZYAN_SUCCESS(ZydisDecoderDecodeFull(&decoder, code.data() + position,
                                                code.size() - position, &inst, ops))) return plan;
        const size_t start = position;
        position += inst.length;
        const auto reg = [&](unsigned i, ZydisRegister r) {
            return i < inst.operand_count_visible &&
                   ops[i].type == ZYDIS_OPERAND_TYPE_REGISTER && ops[i].reg.value == r;
        };
        const auto mem = [&](unsigned i, ZydisRegister base, u32 bytes, u32& offset) {
            if (i >= inst.operand_count_visible || ops[i].type != ZYDIS_OPERAND_TYPE_MEMORY ||
                ops[i].mem.base != base || ops[i].mem.index != ZYDIS_REGISTER_NONE ||
                ops[i].mem.segment != ZYDIS_REGISTER_DS || ops[i].size != bytes * 8 ||
                inst.address_width != 64 ||
                (ops[i].mem.disp.has_displacement && ops[i].mem.disp.value < 0)) return false;
            const u64 disp = ops[i].mem.disp.has_displacement ? ops[i].mem.disp.value : 0;
            if (disp % 4 || disp > MaxTableBytes - bytes) return false;
            offset = static_cast<u32>(disp);
            return true;
        };
        if (mask_step) {
            if (mask_step == 1 && inst.mnemonic == ZYDIS_MNEMONIC_MOV && reg(0, ZYDIS_REGISTER_R10) &&
                ops[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE &&
                ops[1].imm.value.u == 0xFFFFFFFFFFFFULL) {
                mask_step = 2;
                continue;
            }
            if (mask_step == 2 && inst.mnemonic == ZYDIS_MNEMONIC_AND &&
                reg(0, ZYDIS_REGISTER_RDI) && reg(1, ZYDIS_REGISTER_R10)) {
                mask_step = 0;
                continue;
            }
            return plan;
        }
        // Current walkers start with the fault-recovery ABI setup. Neither instruction
        // reads a table. The clearing recovery epilogue follows the first RET.
        if (start == 0 && inst.mnemonic == ZYDIS_MNEMONIC_MOV &&
            reg(0, ZYDIS_REGISTER_R9) && reg(1, ZYDIS_REGISTER_RSP)) continue;
        if (start == 3 && inst.mnemonic == ZYDIS_MNEMONIC_LEA &&
            reg(0, ZYDIS_REGISTER_R8) && ops[1].type == ZYDIS_OPERAND_TYPE_MEMORY &&
            ops[1].mem.base == ZYDIS_REGISTER_RIP) continue;
        if (inst.mnemonic == ZYDIS_MNEMONIC_RET && inst.operand_count_visible == 0 &&
            saved.empty() && current == -1 && !pushed && !loaded) {
            for (auto& node : plan.nodes) {
                std::ranges::sort(node.reads, {}, &Range::offset);
                std::vector<Range> merged;
                for (const auto read : node.reads) {
                    if (!merged.empty() && read.offset <= merged.back().offset + merged.back().size) {
                        auto& back = merged.back();
                        back.size = std::max(back.offset + back.size, read.offset + read.size) - back.offset;
                    } else {
                        merged.push_back(read);
                    }
                }
                node.reads = std::move(merged);
            }
            plan.valid = true;
            return plan;
        }
        if (inst.mnemonic == ZYDIS_MNEMONIC_PUSH && reg(0, ZYDIS_REGISTER_RDI) &&
            !pushed && !loaded && saved.size() < 64) {
            saved.push_back(current);
            pushed = true;
            continue;
        }
        if (inst.mnemonic == ZYDIS_MNEMONIC_POP && reg(0, ZYDIS_REGISTER_RDI) &&
            !saved.empty() && !pushed && !loaded) {
            current = saved.back();
            saved.pop_back();
            continue;
        }
        u32 offset = 0;
        if (inst.mnemonic == ZYDIS_MNEMONIC_MOV && reg(0, ZYDIS_REGISTER_RDI) &&
            mem(1, ZYDIS_REGISTER_RDI, 8, offset) && pushed && plan.nodes.size() < 1024) {
            if (current < 0) {
                if (offset + 8 > 16 * 4) return plan;
            } else {
                // A child pointer is itself a dependency: sync it before reading it.
                add_read(current, offset, 8);
            }
            plan.nodes.push_back({current, offset, 0, {}});
            current = static_cast<s32>(plan.nodes.size() - 1);
            pushed = false;
            mask_step = 1;
            continue;
        }
        if (inst.mnemonic == ZYDIS_MNEMONIC_MOV && reg(0, ZYDIS_REGISTER_R10D) &&
            mem(1, ZYDIS_REGISTER_RDI, 4, offset) && current >= 0 && !pushed && !loaded) {
            add_read(current, offset, 4);
            loaded = true;
            continue;
        }
        if (inst.mnemonic == ZYDIS_MNEMONIC_MOV && reg(1, ZYDIS_REGISTER_R10D) &&
            mem(0, ZYDIS_REGISTER_RSI, 4, offset) && loaded &&
            offset >= 16 * 4 && offset + 4 <= flat_dwords * 4) {
            loaded = false;
            continue;
        }
        return plan; // Dynamic/indexed offsets or an unknown instruction: reject whole plan.
    }
    return plan;
}

// Sink owns mapping validation, preflight ownership gating, ordered synchronization, and
// safe backing reads. Parent nodes are completely synchronized before child resolution.
template <typename Sink>
bool Execute(const Plan& plan, std::span<const u32> user_data, Sink& sink) {
    if (!plan.valid) return false;
    const auto ud = std::as_bytes(user_data);
    std::vector<VAddr> tables(plan.nodes.size());
    for (size_t i = 0; i < plan.nodes.size(); ++i) {
        const auto& node = plan.nodes[i];
        u64 pointer = 0;
        if (node.parent < 0) {
            if (node.pointer_offset > ud.size() || ud.size() - node.pointer_offset < 8) return false;
            std::memcpy(&pointer, ud.data() + node.pointer_offset, 8);
        } else {
            VAddr at;
            if (static_cast<size_t>(node.parent) >= i || !tables[node.parent] ||
                !CheckedRange(tables[node.parent], node.pointer_offset, 8, at) ||
                !sink.Read(at, &pointer, 8)) return false;
        }
        const VAddr table = pointer & 0xFFFFFFFFFFFFULL;
        tables[i] = table;
        if (!node.extent) continue;
        VAddr at;
        if (!table) return false;
        // The table base and unused gaps need not be mapped. Sync validates only
        // the individual byte ranges the generated walker actually reads.
        for (const auto read : node.reads) {
            if (!CheckedRange(table, read.offset, read.size, at) ||
                !sink.Sync(at, read.size)) return false;
        }
    }
    return true;
}

// Both probes run without owner-only tracker access. SyncSrtRange is called only
// after the drain transfers ownership to Stage A, and rechecks the exact range.
template <typename Sink>
bool SyncIfNeeded(Sink& sink, VAddr address, u64 size) {
    // Pending first: Stage B may finish a packet between these probes. If its
    // pending entry is already retired, the shared query must observe its range.
    if (!sink.Pending(address, size) && !sink.WrittenShared(address, size)) return true;
    sink.Drain();
    return sink.DownloadExact(address, size);
}
} // namespace Vulkan::SrtSync
