// SPDX-License-Identifier: GPL-2.0-or-later
// Exercise the real SPIR-V emitter with global DMA disabled. No game/GPU needed.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <spirv/unified1/spirv.hpp11>
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/ir/ir_emitter.h"
#include "shader_recompiler/ir/passes/ir_passes.h"

static void SetEnv(const char* key, const char* value) {
#ifdef _WIN32
    assert(_putenv_s(key, value) == 0);
#else
    assert(setenv(key, value, 1) == 0);
#endif
}

static void CheckMaterialAnalysis() {
    using namespace Shader;
    SetEnv("BB_DIRECT_MEMORY_ACCESS", "0");
    struct Case { const char* title; const char* exe; u64 hash; const char* toggle; bool dma; };
    for (const auto& c : {
        Case{"CUSA02320", "/app0/big3-ps4_Shipping.elf", 0xc6ee45bb, "1", true},
        Case{"CUSA03282", "/app0/eboot.bin", 0xc6ee45bb, "1", true},
        Case{"CUSA02320", "/app0/big3-ps4_Shipping.elf", 0xc6ee45bb, "0", false},
        Case{"CUSA02320", "/app0/big3-ps4_Shipping.elf", 0xe23c9e31, "1", false},
        Case{"CUSA02320", "/app0/big2-ps4_Shipping.elf", 0xc6ee45bb, "1", false},
        Case{"CUSA02320", "/app0/eboot.bin", 0xc6ee45bb, "1", false}}) {
        SetEnv("UNCHARTED_TITLE_ID", c.title);
        SetEnv("UNCHARTED_EXEC_PATH", c.exe);
        SetEnv("UNCHARTED_U3_MATERIAL_DMA", c.toggle);
        Info info{};
        info.hw_stage = HwStage::Fragment;
        info.sw_stage = SwStage::Fragment;
        info.pgm_hash = c.hash;
        Common::ObjectPool<IR::Inst> pool;
        IR::Block block(pool);
        IR::IREmitter ir(block);
        (void)ir.ReadConst(ir.CompositeConstruct(ir.Imm32(0x10000u), ir.Imm32(0u)),
                           ir.Imm32(0u));
        IR::Program program(info);
        program.blocks.push_back(&block);
        program.post_order_blocks.push_back(&block);
        Profile profile{};
        Optimization::CollectShaderInfoPass(program, profile);
        assert(info.uses_dma == c.dma);
        assert(info.buffers.size() == (c.dma ? 3 : 1));
    }
    SetEnv("UNCHARTED_U3_MATERIAL_DMA", "1");
}

int main(int argc, char** argv) {
#ifdef _WIN32
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    CheckMaterialAnalysis();
    using namespace Shader;
    const std::filesystem::path dir = argc > 1 ? argv[1] : ".";
    std::filesystem::create_directories(dir);
    for (bool dma : {false, true}) {
        Info info{};
        info.hw_stage = HwStage::Fragment;
        info.sw_stage = SwStage::Fragment;
        info.pgm_hash = dma ? 0xc6ee45bb : 0xe23c9e31;
        info.has_readconst = true;
        info.uses_dma = dma;
        info.buffers.push_back({.used_types = IR::Type::U32,
                                .buffer_type = BufferType::Flatbuf});
        if (dma) {
            info.readconst_types = Info::ReadConstType::Dynamic;
            info.buffers.push_back({.used_types = IR::Type::U64,
                                    .buffer_type = BufferType::BdaPagetable,
                                    .is_written = true});
            info.buffers.push_back({.used_types = IR::Type::U32,
                                    .buffer_type = BufferType::FaultBuffer,
                                    .is_written = true});
        }
        RuntimeInfo runtime{};
        runtime.Initialize(info.hw_stage, info.sw_stage);
        runtime.hw.fs.color_buffers[0].num_format = AmdGpu::NumberFormat::Float;
        Common::ObjectPool<IR::Inst> pool;
        IR::Block block(pool);
        IR::IREmitter ir(block);
        const auto base = ir.CompositeConstruct(ir.Imm32(0x10000u), ir.Imm32(0u));
        const auto value = ir.ReadConst(base, ir.Imm32(0u));
        info.stores.Set(IR::Attribute::RenderTarget0, 0);
        ir.SetAttribute(IR::Attribute::RenderTarget0, ir.BitCast<IR::F32>(value), 0);
        ir.Epilogue();
        IR::Program program(info);
        program.blocks.push_back(&block);
        program.syntax_list.push_back({.data = {.block = &block},
                                       .type = IR::AbstractSyntaxNode::Type::Block});
        program.syntax_list.push_back({.type = IR::AbstractSyntaxNode::Type::Return});
        Profile profile{};
        profile.supported_spirv = 0x00010600;
        profile.support_int64 = true;
        profile.sparse_page_shift = 16;
        Backend::Bindings bindings{};
        const auto code = Backend::SPIRV::EmitSPIRV(profile, runtime, program, bindings);
        u32 dynamic_id = 0;
        for (size_t i = 5; i < code.size();) {
            const u32 count = code[i] >> 16;
            assert(count && i + count <= code.size());
            if ((code[i] & 0xffff) == u32(spv::Op::OpName) && count >= 3 &&
                std::strcmp(reinterpret_cast<const char*>(&code[i + 2]),
                            "read_const_dynamic") == 0) {
                dynamic_id = code[i + 1];
            }
            i += count;
        }
        u32 calls = 0;
        for (size_t i = 5; i < code.size(); i += code[i] >> 16) {
            if ((code[i] & 0xffff) == u32(spv::Op::OpFunctionCall) &&
                (code[i] >> 16) >= 4 && dynamic_id && code[i + 3] == dynamic_id) {
                ++calls;
            }
        }
        assert(dma ? (dynamic_id != 0 && calls == 1) : (dynamic_id == 0 && calls == 0));
        std::ofstream out(dir / (dma ? "material-dma.spv" : "material-flat.spv"),
                          std::ios::binary);
        out.write(reinterpret_cast<const char*>(code.data()), code.size() * sizeof(u32));
        assert(out.good());
    }
    std::puts("material SRT emitter: per-shader DMA and ordinary flat path passed");
}
