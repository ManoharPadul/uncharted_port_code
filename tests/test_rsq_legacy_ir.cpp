// SPDX-License-Identifier: GPL-2.0-or-later
// CPU structural regression for actual Translator dispatch, not numeric/GPU execution.
// The reference gates this legacy behavior behind GOW3_CLAMP_LEGACY_MATH; this test covers
// only the dedicated RSQ legacy operation requested for Main, without that broader switch.
#include <array>
#include <bit>
#include <cassert>
#include <cstdio>

#include "common/object_pool.h"
#include "shader_recompiler/frontend/translate/translate.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/runtime_info.h"

namespace {
using namespace Shader;

const IR::Inst& ExpectInst(const IR::Value& value, IR::Opcode opcode) {
    assert(!value.IsImmediate());
    const auto* inst = value.TryInst();
    assert(inst && inst->GetOpcode() == opcode);
    return *inst;
}

void ExpectFloatBits(const IR::Value& value, u32 bits) {
    assert(value.IsImmediate() && value.Type() == IR::Type::F32);
    assert(std::bit_cast<u32>(value.F32()) == bits);
}

void CheckTranslation(Gcn::Opcode opcode, u32 input_bits) {
    Common::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    Info info{};
    info.hw_stage = HwStage::Compute;
    info.sw_stage = SwStage::Compute;
    RuntimeInfo runtime{};
    runtime.hw_stage = HwStage::Compute;
    runtime.sw_stage = SwStage::Compute;
    Profile profile{};
    Gcn::Translator translator{info, runtime, profile};

    Gcn::GcnInst inst{};
    inst.opcode = opcode;
    inst.category = Gcn::InstCategory::VectorALU;
    inst.length = 8;
    inst.src_count = inst.dst_count = 1;
    inst.src[0].field = Gcn::OperandField::LiteralConst;
    inst.src[0].type = Gcn::ScalarType::Float32;
    inst.src[0].code = input_bits;
    inst.dst[0].field = Gcn::OperandField::VectorGPR;
    inst.dst[0].type = Gcn::ScalarType::Float32;
    inst.dst[0].code = 5;
    const std::array instructions{inst};
    translator.Translate(&block, 0, IR::Condition::True, instructions);

    const auto& store = block.back();
    assert(store.GetOpcode() == IR::Opcode::SetVectorRegister);
    assert(store.Arg(0).VectorReg() == IR::VectorReg(5));
    const auto& bits = ExpectInst(store.Arg(1), IR::Opcode::BitCastU32F32);
    IR::Value result = bits.Arg(0);

    if (opcode == Gcn::Opcode::V_RSQ_LEGACY_F32) {
        // Check the complete output graph: ordered zero test selects +0, otherwise the
        // reciprocal square root clamped to finite float bounds reaches the destination.
        assert(block.size() == 6);
        const auto& select = ExpectInst(result, IR::Opcode::SelectF32);
        const auto& equal = ExpectInst(select.Arg(0), IR::Opcode::FPOrdEqual32);
        ExpectFloatBits(equal.Arg(0), input_bits);
        ExpectFloatBits(equal.Arg(1), 0x00000000u);
        ExpectFloatBits(select.Arg(1), 0x00000000u);
        const auto& clamp = ExpectInst(select.Arg(2), IR::Opcode::FPClamp32);
        ExpectFloatBits(clamp.Arg(1), 0xff7fffffu);
        ExpectFloatBits(clamp.Arg(2), 0x7f7fffffu);
        result = clamp.Arg(0);
    } else {
        // Ordinary RSQ must still emit only rsqrt -> bitcast -> register write,
        // including for zero inputs: no legacy zero selection or finite clamp.
        assert(opcode == Gcn::Opcode::V_RSQ_F32);
        assert(block.size() == 3);
    }
    const auto& rsqrt = ExpectInst(result, IR::Opcode::FPRecipSqrt32);
    ExpectFloatBits(rsqrt.Arg(0), input_bits);
}
} // namespace

int main() {
    // Both signed zeros and nonzero literals flow through real opcode dispatch. These
    // checks inspect emitted IR; they do not evaluate rsqrt, comparisons, or FPClamp.
    constexpr std::array inputs{0x00000000u, 0x80000000u, 0x3f800000u, 0x40800000u};
    for (u32 bits : inputs) {
        CheckTranslation(Gcn::Opcode::V_RSQ_LEGACY_F32, bits);
        CheckTranslation(Gcn::Opcode::V_RSQ_F32, bits);
    }
    std::puts("RSQ legacy IR regression: PASS (Translator structure only; no numeric/GPU verification)");
}
