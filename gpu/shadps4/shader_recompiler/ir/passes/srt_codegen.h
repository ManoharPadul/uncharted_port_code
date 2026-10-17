// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <xbyak/xbyak.h>

namespace Shader::Optimization {
inline void BeginSrtWalker(Xbyak::CodeGenerator& c, Xbyak::Label& recovery) {
    // r8/r9 are volatile in the walker ABI and unused by offset generation.
    c.mov(c.r9, c.rsp);
    c.lea(c.r8, c.ptr[c.rip + recovery]);
}

inline void EndSrtWalker(Xbyak::CodeGenerator& c, Xbyak::Label& recovery,
                         unsigned generated_dwords) {
    c.ret();
    c.L(recovery);
    // The fault handler restores entry rsp. Discard all partial flattened table
    // contents, but retain the first 16 user-data registers supplied by the caller.
    if (generated_dwords != 0) {
        c.lea(c.rdi, c.ptr[c.rsi + 16 * sizeof(unsigned)]);
        c.xor_(c.eax, c.eax);
        c.mov(c.ecx, generated_dwords);
        c.cld();
        c.rep();
        c.stosd();
    }
    c.ret();
}

// reg contains the dynamic count. Do not shift that count by the immediate value.
inline void EmitSrtImmediateShiftLeft(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg,
                                      unsigned value) {
    c.mov(c.ecx, reg);
    c.mov(reg, value);
    c.shl(reg, c.cl);
}
}
