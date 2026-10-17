// CPU-only: exercises the real IR, capability collection and SPIR-V backend.
// No visual or numerical GPU result is inferred from this test.
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <spirv/unified1/spirv.hpp11>
#include "common/object_pool.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/frontend/translate/translate.h"
#include "shader_recompiler/ir/ir_emitter.h"
#include "shader_recompiler/ir/passes/ir_passes.h"

int main(int argc, char** argv) {
#ifdef _WIN32
    // Test failures belong in the tool log, never a desktop assertion dialog.
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    using namespace Shader;
    const std::filesystem::path dir = argc > 1 ? argv[1] : ".";
    std::filesystem::create_directories(dir);
    for (u32 wave : {32u, 64u}) {
        for (bool empty : {false, true}) {
            Common::ObjectPool<IR::Inst> pool;
            IR::Block block(pool);
            IR::IREmitter ir(block);
            Info info{};
            info.hw_stage = HwStage::Fragment;
            info.sw_stage = SwStage::Fragment;
            RuntimeInfo runtime{};
            runtime.Initialize(info.hw_stage, info.sw_stage);
            runtime.hw.fs.color_buffers[0].num_format = AmdGpu::NumberFormat::Float;
            const auto lane = ir.LaneId();
            const auto exec = empty ? ir.Imm1(false) : ir.INotEqual(lane, ir.Imm32(0u));
            const auto value = ir.ReadFirstLane(lane, exec);
            assert(value.Inst()->GetOpcode() == IR::Opcode::ReadFirstLane);
            assert(value.Inst()->Arg(1) == exec);
            ir.SetAttribute(IR::Attribute::RenderTarget0, ir.BitCast<IR::F32>(value), 0);
            ir.Epilogue();
            IR::Program program(info);
            program.blocks.push_back(&block);
            program.post_order_blocks.push_back(&block);
            program.syntax_list.push_back({.data = {.block = &block},
                                           .type = IR::AbstractSyntaxNode::Type::Block});
            program.syntax_list.push_back({.type = IR::AbstractSyntaxNode::Type::Return});
            Profile profile{};
            profile.supported_spirv = 0x00010600;
            profile.subgroup_size = wave;
            Optimization::CollectShaderInfoPass(program, profile);
            assert(info.uses_lane_id && info.uses_group_ballot && info.uses_group_shuffle);
            Backend::Bindings bindings{};
            const auto code = Backend::SPIRV::EmitSPIRV(profile, runtime, program, bindings);
            unsigned ballots = 0, first = 0, shuffles = 0, broadcast = 0, selects = 0;
            bool ballot_cap = false, shuffle_cap = false;
            for (size_t i = 5; i < code.size();) {
                const auto count = code[i] >> 16;
                assert(count && i + count <= code.size());
                const auto op = spv::Op(code[i] & 0xffff);
                ballots += op == spv::Op::OpGroupNonUniformBallot;
                first += op == spv::Op::OpGroupNonUniformBallotFindLSB;
                shuffles += op == spv::Op::OpGroupNonUniformShuffle;
                broadcast += op == spv::Op::OpGroupNonUniformBroadcastFirst;
                selects += op == spv::Op::OpSelect;
                if (op == spv::Op::OpCapability) {
                    ballot_cap |= code[i + 1] == u32(spv::Capability::GroupNonUniformBallot);
                    shuffle_cap |= code[i + 1] == u32(spv::Capability::GroupNonUniformShuffle);
                }
                i += count;
            }
            assert(ballots == 1 && first == 1 && shuffles == 1 && broadcast == 0);
            assert(selects >= 1 && ballot_cap && shuffle_cap);
            std::ofstream out(dir / ("exec-lane-" + std::to_string(wave) +
                                      (empty ? "-empty.spv" : "-masked.spv")), std::ios::binary);
            out.write(reinterpret_cast<const char*>(code.data()), code.size() * sizeof(u32));
            assert(out.good());
        }
    }
    // Verify the guest instruction forwards EXEC, rather than only testing the IR helper.
    Common::ObjectPool<IR::Inst> pool;
    IR::Block block(pool);
    Info info{};
    info.hw_stage = HwStage::Compute;
    info.sw_stage = SwStage::Compute;
    RuntimeInfo runtime{};
    runtime.Initialize(info.hw_stage, info.sw_stage);
    Profile profile{};
    Gcn::Translator translator{info, runtime, profile};
    Gcn::GcnInst inst{};
    inst.opcode = Gcn::Opcode::V_READFIRSTLANE_B32;
    inst.category = Gcn::InstCategory::VectorALU;
    inst.src_count = inst.dst_count = 1;
    inst.src[0].field = Gcn::OperandField::VectorGPR;
    inst.src[0].type = Gcn::ScalarType::Uint32;
    inst.src[0].code = 0;
    inst.dst[0].field = Gcn::OperandField::ScalarGPR;
    inst.dst[0].type = Gcn::ScalarType::Uint32;
    inst.dst[0].code = 5;
    const std::array instructions{inst};
    translator.Translate(&block, 0, IR::Condition::True, instructions);
    bool found = false;
    for (const auto& operation : block) {
        if (operation.GetOpcode() == IR::Opcode::ReadFirstLane) {
            assert(operation.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetExec);
            found = true;
        }
    }
    assert(found);
    std::puts("EXEC lane: translator/IR/ballot/shuffle/empty-mask/capabilities PASS (CPU only)");
}
