// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <array>
#include <vector>
#include <algorithm>
#include <windows.h>
#include "common/signal_context.h"
#include "shader_recompiler/ir/passes/srt_codegen.h"
#include "video_core/amdgpu/pixel_format.h"

static uintptr_t walker_begin{}, walker_end{};
static unsigned fault_count{};
static LONG CALLBACK RecoverWalker(EXCEPTION_POINTERS* ctx) {
    const auto pc = ctx->ContextRecord->Rip;
    if (ctx->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION ||
        pc < walker_begin || pc >= walker_end || Common::IsWriteError(ctx)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    ++fault_count;
    return Common::RecoverSrtReadFault(ctx) ? EXCEPTION_CONTINUE_EXECUTION
                                          : EXCEPTION_CONTINUE_SEARCH;
}

int main() {
    _set_error_mode(_OUT_TO_STDERR);
    using namespace AmdGpu;
    static_assert(MapNumberConversion(NumberFormat::SnormNz, DataFormat::Format10_10_10_2) ==
                  NumberConversion::None); // exact format 8 from the supplied U1 log
    static_assert(MapNumberConversion(NumberFormat::SnormNz, DataFormat::Format8) ==
                  NumberConversion::Sint8ToSnormNz);
    static_assert(MapNumberConversion(NumberFormat::SnormNz, DataFormat::Format16_16) ==
                  NumberConversion::Sint16ToSnormNz);
    static_assert(MapNumberConversion(NumberFormat::Uscaled, DataFormat::Format32) ==
                  NumberConversion::UintToUscaled);

    // Execute the same generated immediate-left/dynamic-right shift used by the walker.
    for (unsigned value : {1u, 3u, 16u, 0x80000001u}) {
        for (unsigned count : {0u, 1u, 4u, 7u, 31u, 32u, 33u}) {
            Xbyak::CodeGenerator c;
            c.mov(c.r10d, count);
            Shader::Optimization::EmitSrtImmediateShiftLeft(c, c.r10d, value);
            c.mov(c.eax, c.r10d);
            c.ret();
            c.ready();
            assert(c.getCode<unsigned (*)()>()() == (value << (count & 31)));
        }
    }
    CONTEXT state{};
    EXCEPTION_RECORD exception{};
    EXCEPTION_POINTERS ctx{&exception, &state};
    state.R8 = 0x1234;
    state.R9 = 0x5678;
    state.Rip = 0x1000;
    state.Rsp = 0x2000;
    assert(Common::RecoverSrtReadFault(&ctx));
    assert(state.Rip == 0x1234 && state.Rsp == 0x5678);

    // Fault after a partial write and a push, then invoke the SAME code with a
    // valid table. Recovery must clear partial output, restore rsp, and not patch code.
    Xbyak::CodeGenerator walker;
    Xbyak::Label recovery;
    Shader::Optimization::BeginSrtWalker(walker, recovery);
    walker.mov(walker.r10d, walker.dword[walker.rdi]);
    walker.mov(walker.dword[walker.rsi + 64], walker.r10d);
    walker.push(walker.rdi);
    walker.mov(walker.rdi, walker.ptr[walker.rdi + 8]);
    walker.mov(walker.r10d, walker.dword[walker.rdi]);
    walker.mov(walker.dword[walker.rsi + 68], walker.r10d);
    walker.pop(walker.rdi);
    Shader::Optimization::EndSrtWalker(walker, recovery, 3);
    walker.ready();
    walker_begin = reinterpret_cast<uintptr_t>(walker.getCode());
    walker_end = walker_begin + walker.getSize();
    const std::vector<unsigned char> original(walker.getCode(), walker.getCode() + walker.getSize());
    using Walker = void (__attribute__((sysv_abi)) *)(const u64*, u32*);
    const auto invoke = walker.getCode<Walker>();
    auto* handler = AddVectoredExceptionHandler(1, RecoverWalker);
    assert(handler);
    std::array<u64, 2> root{17, 0};
    std::array<u32, 19> flat;
    flat.fill(99);
    invoke(root.data(), flat.data());
    assert(fault_count == 1 && flat[16] == 0 && flat[17] == 0 && flat[18] == 0);
    assert(flat[0] == 99 && flat[15] == 99);
    u32 valid = 42;
    root[1] = reinterpret_cast<uintptr_t>(&valid);
    invoke(root.data(), flat.data());
    assert(fault_count == 1 && flat[16] == 17 && flat[17] == 42);
    assert(std::equal(original.begin(), original.end(), walker.getCode()));
    assert(RemoveVectoredExceptionHandler(handler));
    std::puts("SRT crash regression: PASS (format, shifts, real fault/retry, stack, output, code lifetime)");
}
