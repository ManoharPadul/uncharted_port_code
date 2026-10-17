// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/liverpool_to_vk.h"

int main() {
#ifdef _WIN32
    _set_error_mode(_OUT_TO_STDERR);
#endif
    Vulkan::Program program;
    for (size_t i = 0; i < 32; ++i) {
        auto temporary = std::make_unique<Vulkan::Program>();
        Shader::StageSpecialization spec;
        spec.info = &temporary->info;
        program.InsertPermut({}, std::move(spec), i);
        assert(program.modules[i].spec.info == &program.info);
    }
    Shader::StageSpecialization lookup;
    lookup.info = &program.info;
    for (const auto& module : program.modules) assert(module.spec == lookup);
    using namespace Vulkan::LiverpoolToVK;
    assert(IsFormatStencilCompatible(vk::Format::eS8Uint));
    assert(IsFormatStencilCompatible(vk::Format::eR8Uint));
    assert(IsFormatStencilCompatible(vk::Format::eR8Unorm));
    assert(!IsFormatStencilCompatible(vk::Format::eD32SfloatS8Uint));
    assert(!IsFormatStencilCompatible(vk::Format::eR8G8B8A8Unorm));
    assert(!IsFormatStencilCompatible(vk::Format::eR16G16Sfloat));
    assert(Filter(AmdGpu::Filter(255)) == vk::Filter::eNearest);
    assert(Filter(AmdGpu::Filter::AnisoLinear) == vk::Filter::eLinear);
    assert(FilterMode(AmdGpu::FilterMode(255)) == vk::SamplerReductionMode::eWeightedAverage);
    assert(MipFilter(AmdGpu::MipFilter(255)) == vk::SamplerMipmapMode::eNearest);
    assert(BorderColor(AmdGpu::BorderColor(255)) == vk::BorderColor::eFloatTransparentBlack);
    assert(ComponentSwizzle(AmdGpu::CompSwizzle(2)) == vk::ComponentSwizzle::eZero);
    assert(DepthCompare(AmdGpu::DepthCompare(255)) == vk::CompareOp::eNever);
    assert(ClampMode(AmdGpu::ClampMode(255)) == vk::SamplerAddressMode::eRepeat);
    std::puts("Pipeline ownership: PASS");
}
