// SPDX-License-Identifier: GPL-2.0-or-later
#include <array>
#include <cassert>
#include <cstdio>
#include <map>
#include "shader_recompiler/ir/passes/srt_codegen.h"
#include "video_core/renderer_vulkan/srt_sync_plan.h"

using namespace Vulkan::SrtSync;

static void Pointer(Xbyak::CodeGenerator& c, unsigned offset) {
    c.push(c.rdi);
    c.mov(c.rdi, c.ptr[c.rdi + offset]);
    c.mov(c.r10, 0xFFFFFFFFFFFFULL);
    c.and_(c.rdi, c.r10);
}
static void Leaf(Xbyak::CodeGenerator& c, unsigned offset, unsigned flat) {
    c.mov(c.r10d, c.dword[c.rdi + offset]);
    c.mov(c.dword[c.rsi + flat], c.r10d);
}
static Plan DecodeCode(Xbyak::CodeGenerator& c, u32 flat = 512) {
    c.ready();
    return Decode({c.getCode(), c.getSize()}, flat);
}

struct FakeSink {
    std::map<VAddr, std::vector<u8>> memory;
    std::map<VAddr, std::vector<u8>> gpu;
    std::map<VAddr, std::vector<u8>> pending;
    std::vector<std::pair<VAddr, u64>> downloads, reads;
    unsigned drains = 0, waits = 0;
    bool fail_download = false, fail_read = false;
    bool complete_during_pending_probe = false, pending_vanishes_at_drain = false;
    bool Mapped(VAddr at, u64 size) {
        for (auto& [base, bytes] : memory) {
            if (at >= base && at - base <= bytes.size() && size <= bytes.size() - (at - base)) return true;
        }
        return false;
    }
    bool Read(VAddr at, void* dst, u64 size) {
        reads.emplace_back(at, size);
        if (fail_read || !Mapped(at, size)) return false;
        for (auto& [base, bytes] : memory) {
            if (at >= base && at - base < bytes.size()) {
                std::memcpy(dst, bytes.data() + at - base, size);
                return true;
            }
        }
        return false;
    }
    static bool Overlap(const auto& ranges, VAddr at, u64 size) {
        for (const auto& [base, bytes] : ranges) {
            if (at < base + bytes.size() && base < at + size) return true;
        }
        return false;
    }
    bool WrittenShared(VAddr at, u64 size) { return Overlap(gpu, at, size); }
    bool Pending(VAddr at, u64 size) {
        if (complete_during_pending_probe) {
            // Reached() sees completion: publication happened before that release.
            for (auto& [base, bytes] : pending) gpu[base] = bytes;
            pending.clear();
            complete_during_pending_probe = false;
        }
        return Overlap(pending, at, size);
    }
    void Drain() {
        ++drains;
        if (!pending_vanishes_at_drain) {
            for (auto& [at, bytes] : pending) gpu[at] = bytes;
        }
        pending.clear();
    }
    bool DownloadExact(VAddr at, u64 size) {
        downloads.emplace_back(at, size);
        if (fail_download) return false;
        if (!WrittenShared(at, size)) return true;
        ++waits;
        // All dirty test ranges are exact table reads; adjacent ranges stay intact.
        const auto found = gpu.find(at);
        if (found == gpu.end() || found->second.size() != size) return false;
        for (auto& [base, bytes] : memory) {
            if (at >= base && at - base < bytes.size()) {
                std::memcpy(bytes.data() + at - base, found->second.data(), size);
                gpu.erase(found);
                return true;
            }
        }
        return false;
    }
    bool Sync(VAddr at, u64 size) {
        return Mapped(at, size) && SyncIfNeeded(*this, at, size);
    }
};

template <typename T> static std::vector<u8> Bytes(T value) {
    std::vector<u8> bytes(sizeof(value));
    std::memcpy(bytes.data(), &value, sizeof(value));
    return bytes;
}

int main() {
    // Actual Xbyak walker including native recovery ABI setup and clearing epilogue.
    Xbyak::CodeGenerator nested;
    Xbyak::Label recovery;
    Shader::Optimization::BeginSrtWalker(nested, recovery);
    Pointer(nested, 0);
    Pointer(nested, 24); // Parent has ONLY this pointer; no scalar leaf loads.
    Leaf(nested, 12, 64);
    nested.pop(nested.rdi);
    nested.pop(nested.rdi);
    Shader::Optimization::EndSrtWalker(nested, recovery, 1);
    const auto plan = DecodeCode(nested, 17);
    assert(plan.valid && plan.nodes.size() == 2);
    assert(plan.nodes[0].parent == -1 && plan.nodes[0].extent == 32);
    assert(plan.nodes[0].reads.size() == 1 && plan.nodes[0].reads[0].offset == 24 &&
           plan.nodes[0].reads[0].size == 8);
    assert(plan.nodes[1].parent == 0 && plan.nodes[1].pointer_offset == 24);

    std::array<u32, 16> ud{};
    const u64 root = 0x1000;
    std::memcpy(ud.data(), &root, 8);
    FakeSink sink;
    sink.memory[0x1000].resize(64); // stale child pointer is zero
    sink.memory[0x2000].resize(64);
    sink.gpu[0x1018] = Bytes(u64{0x2000});
    sink.pending[0x200c] = Bytes(u32{0xaabbccdd});
    assert(Execute(plan, ud, sink));
    assert(sink.drains == 2 && sink.waits == 2);
    assert((sink.downloads == std::vector<std::pair<VAddr, u64>>{{0x1018, 8}, {0x200c, 4}}));
    assert((sink.reads == std::vector<std::pair<VAddr, u64>>{{0x1018, 8}}));
    assert(sink.gpu.empty() && sink.pending.empty());

    // Sparse mapping: neither table base nor unused prefix/gap bytes are mapped.
    // The parent pointer and child leaf are the only required ranges.
    FakeSink sparse;
    sparse.memory[0x1018] = Bytes(u64{0});
    sparse.memory[0x200c] = Bytes(u32{0});
    sparse.gpu[0x1018] = Bytes(u64{0x2000});
    sparse.pending[0x200c] = Bytes(u32{0xaabbccdd});
    assert(!sparse.Mapped(0x1000, 32) && !sparse.Mapped(0x2000, 16));
    assert(Execute(plan, ud, sparse) && sparse.waits == 2);
    assert((sparse.downloads == std::vector<std::pair<VAddr, u64>>{{0x1018, 8}, {0x200c, 4}}));
    // Two static leaf reads separated by an unmapped gap also succeed.
    Xbyak::CodeGenerator gap;
    Pointer(gap, 0);
    Leaf(gap, 16, 64);
    Leaf(gap, 128, 68);
    gap.pop(gap.rdi);
    gap.ret();
    const auto gap_plan = DecodeCode(gap, 18);
    assert(gap_plan.valid && gap_plan.nodes[0].reads.size() == 2);
    FakeSink holes;
    holes.memory[0x1010] = Bytes(u32{7});
    holes.memory[0x1080] = Bytes(u32{9});
    assert(!holes.Mapped(0x1000, 132));
    assert(Execute(gap_plan, ud, holes) && holes.drains == 0);
    holes.memory.erase(0x1080);
    assert(!Execute(gap_plan, ud, holes)); // An actual missing read still fails.

    // Clean tables: no drain, no exact query/download, even on repeated walks.
    sink.drains = sink.waits = 0;
    sink.downloads.clear();
    assert(Execute(plan, ud, sink) && sink.drains == 0 && sink.downloads.empty());
    // GPU bytes next to a requested read are never downloaded.
    sink.gpu[0x2020] = Bytes(u32{7});
    assert(Execute(plan, ud, sink) && sink.drains == 0 && sink.gpu.size() == 1);
    // A conservative pending overlap can disappear at drain: exact owner query avoids wait.
    FakeSink clean;
    assert(SyncIfNeeded(clean, 0x1000, 4) && clean.drains == 0 && clean.waits == 0);
    clean.pending[0x1000] = Bytes(u32{7});
    clean.pending_vanishes_at_drain = true;
    assert(SyncIfNeeded(clean, 0x1000, 4) && clean.drains == 1 && clean.waits == 0);
    FakeSink completing;
    completing.memory[0x1000].resize(4);
    completing.pending[0x1000] = Bytes(u32{42});
    completing.complete_during_pending_probe = true;
    assert(SyncIfNeeded(completing, 0x1000, 4));
    assert(completing.drains == 1 && completing.waits == 1 && completing.gpu.empty());

    // U3 skinning tables can start at non-dword-aligned addresses. x86 walker
    // loads and exact byte publication must preserve that address, not reject it.
    FakeSink unaligned;
    unaligned.memory[0x1001].resize(64);
    unaligned.memory[0x2001].resize(64);
    unaligned.gpu[0x1019] = Bytes(u64{0x2001});
    unaligned.pending[0x200d] = Bytes(u32{0x12345678});
    auto unaligned_ud = ud;
    const u64 unaligned_root = 0x1001;
    std::memcpy(unaligned_ud.data(), &unaligned_root, 8);
    assert(Execute(plan, unaligned_ud, unaligned));
    assert((unaligned.downloads ==
            std::vector<std::pair<VAddr, u64>>{{0x1019, 8}, {0x200d, 4}}));

    // ReadConstWindow is emitted as 256 static loads, coalesced to exactly 1 KiB.
    Xbyak::CodeGenerator window;
    Pointer(window, 8);
    for (unsigned i = 0; i < 256; ++i) Leaf(window, i * 4, 64 + i * 4);
    window.pop(window.rdi);
    window.ret();
    const auto wp = DecodeCode(window, 272);
    assert(wp.valid && wp.nodes.size() == 1 && wp.nodes[0].extent == 1024);
    assert(wp.nodes[0].reads.size() == 1 && wp.nodes[0].reads[0].size == 1024);

    // Indexed pointer AND indexed scalar reads reject the entire cached plan.
    for (bool pointer : {false, true}) {
        Xbyak::CodeGenerator dynamic;
        Pointer(dynamic, 0);
        if (pointer) {
            dynamic.push(dynamic.rdi);
            dynamic.mov(dynamic.rdi, dynamic.ptr[dynamic.rdi + dynamic.r10]);
        } else {
            dynamic.mov(dynamic.r10d, dynamic.dword[dynamic.rdi + dynamic.r10]);
        }
        dynamic.ret();
        const auto dp = DecodeCode(dynamic);
        assert(!dp.valid);
        FakeSink untouched;
        assert(!Execute(dp, ud, untouched) && untouched.drains == 0 && untouched.reads.empty());
    }
    Xbyak::CodeGenerator huge;
    Pointer(huge, 0);
    Leaf(huge, MaxTableBytes, 64);
    huge.pop(huge.rdi);
    huge.ret();
    assert(!DecodeCode(huge).valid);
    Xbyak::CodeGenerator negative;
    Pointer(negative, 0);
    negative.mov(negative.r10d, negative.dword[negative.rdi - 4]);
    negative.ret();
    assert(!DecodeCode(negative).valid);
    Xbyak::CodeGenerator invalid;
    invalid.jmp(invalid.rax);
    assert(!DecodeCode(invalid).valid);
    assert(!Decode({nested.getCode(), 7}, 17).valid);
    assert(!Decode({nested.getCode(), nested.getSize()}, 16).valid);
    assert(!Execute(plan, std::span<const u32>{ud.data(), 1}, sink));
    FakeSink unmapped;
    assert(!Execute(plan, ud, unmapped) && unmapped.drains == 0);
    sink.fail_read = true;
    assert(!Execute(plan, ud, sink));
    sink.fail_read = false;
    sink.fail_download = true;
    sink.gpu[0x1018] = Bytes(u64{0x2000});
    assert(!Execute(plan, ud, sink) && sink.gpu.contains(0x1018));
    VAddr at;
    assert(!CheckedRange(~VAddr{0} - 3, 8, 4, at));
    assert(!CheckedRange(~VAddr{0} - 3, 0, 8, at));

    // Execute generated static code too: ensure decoder sources agree with the actual ABI.
    std::array<u32, 16> parent{}, child{}, real_ud{};
    std::array<u32, 17> flat{};
    child[3] = 0x12345678;
    auto child_ptr = reinterpret_cast<u64>(child.data());
    auto parent_ptr = reinterpret_cast<u64>(parent.data());
    std::memcpy(parent.data() + 6, &child_ptr, 8);
    std::memcpy(real_ud.data(), &parent_ptr, 8);
    using Walker = void PS4_SYSV_ABI (*)(const u32*, u32*);
    nested.getCode<Walker>()(real_ud.data(), flat.data());
    assert(flat[16] == child[3]);
    puts("SRT decoder/static nested dependencies, windows, dynamic rejection, mapping and ownership gates passed");
}
