// SPDX-FileCopyrightText: Copyright 2026 IFreemz, bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string_view>

#include "video_core/renderer_vulkan/vk_dlss.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "../../../dlss_bridge/bbport_dlss_bridge.h"
#endif

namespace Vulkan {

int Dlss::QualityForScale(float scale) {
    // DLAA only for equal sizes: any real upscale needs at least the Quality mode.
    return scale >= 2.9f ? 4 : scale >= 1.95f ? 3 : scale >= 1.65f ? 2 : scale > 1.01f ? 1 : 0;
}

#ifdef _WIN32

namespace {
constexpr wchar_t BridgeName[] = L"uncharted_dlss.dll";
constexpr wchar_t NgxName[] = L"nvngx_dlss.dll";
constexpr wchar_t NgxNrName[] = L"nvngx_dlssnr.dll";

std::filesystem::path ExecutableDirectory() {
    std::wstring path(MAX_PATH, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    path.resize(length);
    return std::filesystem::path{path}.parent_path();
}

void BridgeLog(int warning, const char* message) {
    std::printf("DLSS: %s%s\n", warning ? "warning: " : "", message);
}

bool CollectExtensions(const VkExtensionProperties* required, u32 count,
                       const std::vector<vk::ExtensionProperties>& available,
                       std::vector<std::string>& storage, std::vector<const char*>& enabled) {
    storage.clear();
    for (u32 i = 0; i < count; ++i) {
        const auto& request = required[i];
        const auto match = std::ranges::find_if(available, [&](const auto& extension) {
            return std::strcmp(extension.extensionName.data(), request.extensionName) == 0 &&
                   extension.specVersion >= request.specVersion;
        });
        if (match == available.end()) {
            std::printf("DLSS: missing Vulkan extension %s\n", request.extensionName);
            return false;
        }
        storage.emplace_back(request.extensionName);
    }
    for (const auto& name : storage) {
        if (std::ranges::none_of(enabled, [&](const char* current) { return name == current; })) {
            enabled.push_back(name.c_str());
        }
    }
    return true;
}
} // namespace

struct Dlss::Impl {
    HMODULE module{};
    const BbDlssApi* api{};
    std::vector<std::string> instance_extensions, device_extensions;
    std::vector<std::string> nr_instance_extensions, nr_device_extensions;
    std::optional<FeatureDesc> feature;
    std::optional<FrameGenDesc> frame_gen;
    std::optional<NeuralFeatureDesc> nr_feature;
    int frame_gen_max{};
    std::string problem;
    std::string nr_problem;
    bool eligible{true}, instance_ready{}, device_ready{}, initialized{}, available{};
    bool nr_requested{}, nr_instance_ready{}, nr_device_ready{}, nr_available{};

    void Disable(std::string_view reason) {
        eligible = available = false;
        problem = reason;
        std::printf("DLSS: unavailable (%.*s)\n", int(reason.size()), reason.data());
    }

    void DisableNeural(std::string_view reason) {
        nr_available = false;
        nr_problem = reason;
        std::printf("DLSS-NR: unavailable (%.*s)\n", int(reason.size()), reason.data());
    }
};

Dlss* Dlss::Get() {
    static Dlss* const dlss = []() -> Dlss* {
        const char* setting = std::getenv("BB_DLSS");
        if (setting && setting[0] == '0') {
            return nullptr;
        }
        const auto directory = ExecutableDirectory();
        if (!std::filesystem::is_regular_file(directory / BridgeName) ||
            !std::filesystem::is_regular_file(directory / NgxName)) {
            return nullptr;
        }
        auto* created = new Dlss;
        // The process may end through quick_exit/_exit paths: release NGX first when it can.
        std::atexit([] {
            if (Dlss* live = Get()) {
                live->Shutdown();
            }
        });
        return created;
    }();
    return dlss;
}

Dlss::Dlss() : impl{std::make_unique<Impl>()} {
    const auto directory = ExecutableDirectory();
    impl->module = LoadLibraryW((directory / BridgeName).c_str());
    const auto get_api =
        impl->module ? reinterpret_cast<BbDlssGetApiFn>(GetProcAddress(impl->module, "BbDlssGetApi"))
                     : nullptr;
    impl->api = get_api ? get_api() : nullptr;
    // ABI 1 bridges (DLSS only) still work; Frame Generation needs ABI 2.
    if (!impl->api || impl->api->abi < 1 || impl->api->abi > BBPORT_DLSS_BRIDGE_ABI) {
        impl->Disable("uncharted_dlss.dll is missing or from another version");
        return;
    }
    // NGX writes its logs and model updates here: beside the saves and shader caches.
    std::filesystem::path data = directory / "dlss";
    if (const char* user = std::getenv("BB_GPU_USER_DIR"); user && user[0]) {
        data = std::filesystem::path{user} / "dlss";
    }
    std::error_code error;
    std::filesystem::create_directories(data, error);
    if (!impl->api->Configure(directory.c_str(), data.c_str(), BridgeLog)) {
        impl->Disable("bridge configuration failed");
        return;
    }
    // DLSS Neural Rendering (NGX feature 18) was removed from the application.
    // Keep this path off even if an old launcher setting or user environment variable remains.
    impl->nr_requested = false;
}

bool CollectOptionalNrExtensions(vk::PhysicalDevice physical, std::vector<const char*>& enabled) {
    const auto [result, available] = physical.enumerateDeviceExtensionProperties();
    if (result != vk::Result::eSuccess)
        return false;
    // These are the additional Vulkan interfaces the reference implementation requests when
    // available. NGX's own mandatory requirements are collected separately above.
    static constexpr const char* optional[] = {
        "VK_NVX_binary_import", "VK_NVX_image_view_handle", "VK_KHR_push_descriptor",
        "VK_KHR_buffer_device_address"};
    for (const char* name : optional) {
        const bool present = std::ranges::any_of(available, [&](const auto& extension) {
            return std::strcmp(extension.extensionName.data(), name) == 0;
        });
        if (present && std::ranges::none_of(enabled, [&](const char* current) {
                return std::strcmp(current, name) == 0;
            })) {
            enabled.push_back(name);
        }
    }
    return true;
}

Dlss::~Dlss() {
    Shutdown();
}

void Dlss::AppendInstanceExtensions(std::vector<const char*>& enabled) {
    if (!impl->eligible) {
        return;
    }
    u32 count{};
    const VkExtensionProperties* required{};
    if (!impl->api->InstanceExtensions(&count, &required)) {
        return impl->Disable("instance extension query failed");
    }
    const auto [result, extensions] = vk::enumerateInstanceExtensionProperties();
    if (result != vk::Result::eSuccess ||
        !CollectExtensions(required, count, extensions, impl->instance_extensions, enabled)) {
        return impl->Disable("required Vulkan instance extensions are missing");
    }
    impl->instance_ready = true;
    if (impl->nr_requested && impl->api->abi >= 3 && impl->api->NeuralInstanceExtensions) {
        u32 nr_count{};
        const VkExtensionProperties* nr_required{};
        if (!impl->api->NeuralInstanceExtensions(&nr_count, &nr_required) ||
            !CollectExtensions(nr_required, nr_count, extensions,
                               impl->nr_instance_extensions, enabled)) {
            const char* reason = impl->api->NeuralProblem();
            impl->DisableNeural(reason ? reason : "required DLSS-NR Vulkan instance extensions are missing");
        } else {
            impl->nr_instance_ready = true;
        }
    }
}

void Dlss::AppendDeviceExtensions(vk::Instance instance, vk::PhysicalDevice physical,
                                  std::vector<const char*>& enabled) {
    if (!impl->eligible || !impl->instance_ready) {
        return;
    }
    const auto properties = physical.getProperties();
    if (properties.vendorID != 0x10de) {
        return impl->Disable("not an NVIDIA GPU");
    }
    const auto [result, extensions] = physical.enumerateDeviceExtensionProperties();
    if (result != vk::Result::eSuccess) {
        return impl->Disable("Vulkan device extension query failed");
    }
    bool dlss_device_ready = false;
    if (impl->api->DeviceExtensions) {
        u32 count{};
        const VkExtensionProperties* required{};
        if (impl->api->DeviceExtensions(instance, physical, &count, &required) &&
            CollectExtensions(required, count, extensions, impl->device_extensions, enabled)) {
            dlss_device_ready = true;
        } else {
            impl->problem = "this GPU or driver does not support DLSS (GeForce RTX needed)";
            std::printf("DLSS: unavailable (%s)\n", impl->problem.c_str());
        }
    }
    if (impl->nr_requested && impl->nr_instance_ready && impl->api->abi >= 3 &&
        impl->api->NeuralDeviceExtensions) {
        u32 count{};
        const VkExtensionProperties* required{};
        if (impl->api->NeuralDeviceExtensions(instance, physical, &count, &required) &&
            CollectExtensions(required, count, extensions, impl->nr_device_extensions, enabled) &&
            CollectOptionalNrExtensions(physical, enabled)) {
            impl->nr_device_ready = true;
            std::printf("DLSS-NR: NGX feature 18 and required Vulkan extensions passed device checks\n");
        } else {
            const char* reason = impl->api->NeuralProblem();
            impl->DisableNeural(reason ? reason : "required DLSS-NR Vulkan device extensions are missing");
        }
    } else if (impl->nr_requested && impl->nr_problem.empty()) {
        impl->DisableNeural("DLSS-NR Vulkan instance requirements were not satisfied");
    }
    impl->device_ready = dlss_device_ready || impl->nr_device_ready;
}

void Dlss::Initialize(vk::Instance instance, vk::PhysicalDevice physical, vk::Device device) {
    if (!impl->eligible || !impl->device_ready || impl->initialized) {
        return;
    }
    impl->initialized = true;
    if (!impl->api->Initialize(instance, physical, device,
                               VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr,
                               VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr)) {
        return impl->Disable("NVIDIA NGX initialization failed (update the GPU driver)");
    }
    impl->available = impl->api->abi >= 3 && impl->api->SuperSamplingAvailable
                          ? impl->api->SuperSamplingAvailable() != 0
                          : true;
    impl->nr_available = impl->nr_requested && impl->nr_device_ready && impl->api->abi >= 3 &&
                         impl->api->NeuralAvailable && impl->api->NeuralAvailable() != 0;
    if (impl->available) {
        std::printf("DLSS: ready\n");
    } else {
        impl->problem = "DLSS Super Resolution is unsupported by this runtime or driver";
        std::printf("DLSS: unavailable (%s)\n", impl->problem.c_str());
    }
    if (impl->nr_available) {
        std::printf("DLSS-NR: ready; not active until a frame evaluation succeeds\n");
    } else if (impl->nr_requested) {
        const char* reason = impl->api->abi >= 3 && impl->api->NeuralProblem
                                 ? impl->api->NeuralProblem()
                                 : nullptr;
        impl->DisableNeural(reason ? reason : "NGX feature 18 initialization is unsupported");
    }
    if (impl->api->abi >= 2) {
        impl->frame_gen_max = std::max(0, impl->api->FrameGenMaxCount());
    } else {
        std::printf("DLSS: uncharted_dlss.dll predates Frame Generation (rebuild it with "
                    "packaging/windows/build_dlss.sh)\n");
    }
}

bool Dlss::Available() const {
    return impl->available;
}

std::string Dlss::Problem() const {
    return impl->problem;
}

bool Dlss::HasFeature(const FeatureDesc& desc) const {
    return impl->feature && *impl->feature == desc;
}

bool Dlss::CreateFeature(vk::CommandBuffer command, const FeatureDesc& desc) {
    if (!impl->available) {
        return false;
    }
    impl->feature.reset();
    const BbDlssFeature feature{desc.input_width,  desc.input_height, desc.output_width,
                                desc.output_height, desc.quality,      0,
                                0,                  desc.hdr ? 1 : 0};
    if (!impl->api->CreateFeature(command, &feature)) {
        return false;
    }
    impl->feature = desc;
    return true;
}

bool Dlss::Evaluate(vk::CommandBuffer command, const Frame& frame) {
    if (!impl->available || !impl->feature) {
        return false;
    }
    const auto image = [](const Resource& r) {
        const vk::ImageSubresourceRange range{r.aspect, 0, 1, 0, 1};
        return BbDlssImage{r.image,
                           r.view,
                           static_cast<VkImageSubresourceRange>(range),
                           static_cast<VkFormat>(r.format),
                           r.width,
                           r.height};
    };
    const BbDlssEvaluate parameters{image(frame.color),  image(frame.depth), image(frame.motion),
                                    image(frame.output), frame.jitter_x,     frame.jitter_y,
                                    frame.reset ? 1 : 0, frame.frame_ms,     frame.sharpness};
    return impl->api->Evaluate(command, &parameters) != 0;
}

void Dlss::ReleaseFeature() {
    impl->feature.reset();
    if (impl->api) {
        impl->api->ReleaseFeature();
    }
}

int Dlss::FrameGenMaxCount() const {
    return impl->available ? impl->frame_gen_max : 0;
}

bool Dlss::NeuralRequested() const {
    return impl->nr_requested;
}

bool Dlss::NeuralAvailable() const {
    return impl->nr_available;
}

std::string Dlss::NeuralProblem() const {
    if (!impl->nr_problem.empty())
        return impl->nr_problem;
    if (impl->api && impl->api->abi >= 3 && impl->api->NeuralProblem) {
        if (const char* reason = impl->api->NeuralProblem())
            return reason;
    }
    return {};
}

bool Dlss::HasNeuralFeature(const NeuralFeatureDesc& desc) const {
    return impl->nr_feature && *impl->nr_feature == desc;
}

bool Dlss::CreateNeuralFeature(vk::CommandBuffer command, const NeuralFeatureDesc& desc) {
    if (!NeuralAvailable() || impl->api->abi < 3 || !impl->api->NeuralCreate)
        return false;
    impl->nr_feature.reset();
    const BbDlssNrFeature feature{desc.width, desc.height};
    if (!impl->api->NeuralCreate(command, &feature)) {
        impl->nr_available = false;
        impl->nr_problem = NeuralProblem();
        if (impl->nr_problem.empty())
            impl->nr_problem = "NGX could not create the feature 18 pass";
        return false;
    }
    impl->nr_feature = desc;
    return true;
}

bool Dlss::EvaluateNeural(vk::CommandBuffer command, const NeuralFrame& frame) {
    if (!NeuralAvailable() || !impl->nr_feature || impl->api->abi < 3 ||
        !impl->api->NeuralEvaluate)
        return false;
    const auto image = [](const Resource& r) {
        const vk::ImageSubresourceRange range{r.aspect, 0, 1, 0, 1};
        return BbDlssImage{r.image,
                           r.view,
                           static_cast<VkImageSubresourceRange>(range),
                           static_cast<VkFormat>(r.format),
                           r.width,
                           r.height};
    };
    const BbDlssNrEvaluate evaluate{
        image(frame.color), image(frame.depth), image(frame.motion), image(frame.output),
        frame.output.width, frame.output.height, frame.depth_inverted ? 1 : 0,
        frame.reset ? 1 : 0, frame.motion_scale_x, frame.motion_scale_y};
    if (!impl->api->NeuralEvaluate(command, &evaluate)) {
        impl->nr_available = false;
        impl->nr_problem = NeuralProblem();
        if (impl->nr_problem.empty())
            impl->nr_problem = "NGX rejected a DLSS-NR frame";
        return false;
    }
    return true;
}

void Dlss::ReleaseNeuralFeature() {
    impl->nr_feature.reset();
    if (impl->api && impl->api->abi >= 3 && impl->api->NeuralRelease)
        impl->api->NeuralRelease();
}

bool Dlss::HasFrameGen(const FrameGenDesc& desc) const {
    return impl->frame_gen && *impl->frame_gen == desc;
}

bool Dlss::CreateFrameGen(vk::CommandBuffer command, const FrameGenDesc& desc) {
    if (FrameGenMaxCount() < 1) {
        return false;
    }
    impl->frame_gen.reset();
    const BbDlssgFeature feature{desc.width, desc.height, static_cast<VkFormat>(desc.format),
                                 desc.render_width, desc.render_height};
    if (!impl->api->FrameGenCreate(command, &feature)) {
        return false;
    }
    impl->frame_gen = desc;
    return true;
}

bool Dlss::EvaluateFrameGen(vk::CommandBuffer command, const FrameGenFrame& frame) {
    if (!impl->frame_gen) {
        return false;
    }
    const auto image = [](const Resource& r) {
        const vk::ImageSubresourceRange range{r.aspect, 0, 1, 0, 1};
        return BbDlssImage{r.image,
                           r.view,
                           static_cast<VkImageSubresourceRange>(range),
                           static_cast<VkFormat>(r.format),
                           r.width,
                           r.height};
    };
    const BbDlssgEvaluate parameters{
        image(frame.backbuffer), image(frame.depth),  image(frame.motion), image(frame.output),
        frame.hudless.image ? image(frame.hudless) : BbDlssImage{},
        frame.jitter_x,          frame.jitter_y,      frame.camera_near,   frame.camera_far,
        frame.camera_fov,        frame.depth_inverted ? 1 : 0,             frame.reset ? 1 : 0,
        frame.count,             frame.index};
    return impl->api->FrameGenEvaluate(command, &parameters) != 0;
}

void Dlss::ReleaseFrameGen() {
    impl->frame_gen.reset();
    if (impl->api && impl->api->abi >= 2) {
        impl->api->FrameGenRelease();
    }
}

void Dlss::Shutdown() {
    impl->available = false;
    impl->feature.reset();
    impl->frame_gen.reset();
    impl->nr_feature.reset();
    if (impl->api && impl->initialized) {
        impl->api->Shutdown();
        impl->initialized = false;
    }
}

#else

struct Dlss::Impl {};
Dlss::Dlss() = default;
Dlss::~Dlss() = default;
Dlss* Dlss::Get() {
    return nullptr;
}
void Dlss::AppendInstanceExtensions(std::vector<const char*>&) {}
void Dlss::AppendDeviceExtensions(vk::Instance, vk::PhysicalDevice, std::vector<const char*>&) {}
void Dlss::Initialize(vk::Instance, vk::PhysicalDevice, vk::Device) {}
void Dlss::Shutdown() {}
bool Dlss::Available() const {
    return false;
}
std::string Dlss::Problem() const {
    return {};
}
bool Dlss::NeuralRequested() const { return false; }
bool Dlss::NeuralAvailable() const { return false; }
std::string Dlss::NeuralProblem() const { return {}; }
bool Dlss::HasFeature(const FeatureDesc&) const {
    return false;
}
bool Dlss::CreateFeature(vk::CommandBuffer, const FeatureDesc&) {
    return false;
}
bool Dlss::Evaluate(vk::CommandBuffer, const Frame&) {
    return false;
}
void Dlss::ReleaseFeature() {}
bool Dlss::HasNeuralFeature(const NeuralFeatureDesc&) const { return false; }
bool Dlss::CreateNeuralFeature(vk::CommandBuffer, const NeuralFeatureDesc&) { return false; }
bool Dlss::EvaluateNeural(vk::CommandBuffer, const NeuralFrame&) { return false; }
void Dlss::ReleaseNeuralFeature() {}
int Dlss::FrameGenMaxCount() const {
    return 0;
}
bool Dlss::HasFrameGen(const FrameGenDesc&) const {
    return false;
}
bool Dlss::CreateFrameGen(vk::CommandBuffer, const FrameGenDesc&) {
    return false;
}
bool Dlss::EvaluateFrameGen(vk::CommandBuffer, const FrameGenFrame&) {
    return false;
}
void Dlss::ReleaseFrameGen() {}

#endif

} // namespace Vulkan
