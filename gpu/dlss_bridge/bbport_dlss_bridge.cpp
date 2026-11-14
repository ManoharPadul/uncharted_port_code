// SPDX-FileCopyrightText: Copyright 2026 IFreemz (shadps4_dlss bridge), bbport contributors
// SPDX-License-Identifier: MIT
//
// uncharted_dlss.dll: the only part of the project that uses the NVIDIA DLSS (NGX) SDK. Built with
// MSVC (the SDK's libraries are MSVC only); the port loads it at run time.
// Adapted from IFreemz/shadPS4-Bloodborne-DLSS-FSR (dlss_bridge).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include "bbport_dlss_bridge.h" // Vulkan first: the NGX headers expect its types

#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_vk.h>
#include <nvsdk_ngx_helpers_vk.h>
#include <nvsdk_ngx_helpers_dlssg_vk.h>

namespace {

constexpr char ProjectId[] = "42359704-c9f3-4806-9fb5-d469000fdb8a";
constexpr char EngineVersion[] = "bbport-windows";

struct State {
    BbDlssLogFn log{};
    std::wstring dll_directory;
    std::wstring data_directory;
    const wchar_t* dll_path{};
    NVSDK_NGX_FeatureCommonInfo common{};
    NVSDK_NGX_FeatureDiscoveryInfo discovery{};
    NVSDK_NGX_FeatureDiscoveryInfo discovery_fg{}; // Frame Generation
    NVSDK_NGX_FeatureDiscoveryInfo discovery_nr{}; // Neural Rendering, NGX feature 18
    NVSDK_NGX_Parameter* capabilities{};
    NVSDK_NGX_Parameter* parameters{};
    NVSDK_NGX_Handle* feature{};
    BbDlssFeature feature_desc{};
    // Frame Generation: its own parameter map (NVIDIA's advice with two features).
    NVSDK_NGX_Parameter* fg_parameters{};
    NVSDK_NGX_Handle* fg_feature{};
    BbDlssgFeature fg_desc{};
    bool fg_device_supported{};
    int32_t fg_max_count{};
    NVSDK_NGX_Parameter* nr_parameters{};
    NVSDK_NGX_Handle* nr_feature{};
    BbDlssNrFeature nr_desc{};
    bool nr_requested{};
    bool nr_device_supported{};
    bool nr_available{};
    bool nr_running{};
    std::string nr_problem;
    // Extensions of both features, without duplicates.
    std::vector<VkExtensionProperties> instance_extensions, device_extensions;
    std::vector<VkExtensionProperties> nr_instance_extensions, nr_device_extensions;
    VkDevice device{};
    bool configured{};
    bool initialized{};
    bool dlss_available{};
} state;

template <typename... Args>
void Log(int warning, const char* format, Args... args) {
    if (!state.log)
        return;
    std::array<char, 1024> text{};
    std::snprintf(text.data(), text.size(), format, args...);
    state.log(warning, text.data());
}

bool Check(const char* operation, NVSDK_NGX_Result result) {
    if (NVSDK_NGX_FAILED(result)) {
        Log(1, "%s failed: 0x%08x", operation, static_cast<unsigned>(result));
        return false;
    }
    return true;
}

void NVSDK_CONV NgxLog(const char* message, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) {
    Log(0, "NGX: %s", message ? message : "");
}

int32_t Configure(const wchar_t* dll_directory, const wchar_t* data_directory, BbDlssLogFn log) {
    state.log = log;
    state.dll_directory = dll_directory ? dll_directory : L".";
    state.data_directory = data_directory ? data_directory : L".";
    state.dll_path = state.dll_directory.c_str();
    state.common.PathListInfo = {&state.dll_path, 1};
    state.common.LoggingInfo = {NgxLog, NVSDK_NGX_LOGGING_LEVEL_OFF, false};
    state.discovery.SDKVersion = NVSDK_NGX_Version_API;
    state.discovery.FeatureID = NVSDK_NGX_Feature_SuperSampling;
    state.discovery.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
    state.discovery.Identifier.v.ProjectDesc = {ProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM,
                                                EngineVersion};
    state.discovery.ApplicationDataPath = state.data_directory.c_str();
    state.discovery.FeatureInfo = &state.common;
    state.discovery_fg = state.discovery;
    state.discovery_fg.FeatureID = NVSDK_NGX_Feature_FrameGeneration;
    state.discovery_nr = state.discovery;
    state.discovery_nr.FeatureID = static_cast<NVSDK_NGX_Feature>(18);
    state.configured = true;
    return 1;
}

int32_t SetNeuralEnabled(int32_t enabled) {
    state.nr_requested = enabled != 0;
    state.nr_available = false;
    state.nr_running = false;
    state.nr_device_supported = false;
    state.nr_problem.clear();
    if (!state.nr_requested)
        return 1;
    std::error_code error;
    const auto runtime = std::filesystem::path{state.dll_directory} / L"nvngx_dlssnr.dll";
    if (!std::filesystem::is_regular_file(runtime, error)) {
        state.nr_problem = "nvngx_dlssnr.dll is missing from the build bin folder";
        Log(1, "DLSS-NR: %s", state.nr_problem.c_str());
        return 0;
    }
    Log(0, "DLSS-NR: enabled; checking NGX feature 18 before Vulkan device creation");
    return 1;
}

void Merge(std::vector<VkExtensionProperties>& into, const VkExtensionProperties* add,
           uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) {
        const auto same = std::find_if(into.begin(), into.end(), [&](const auto& have) {
            return std::strcmp(have.extensionName, add[i].extensionName) == 0;
        });
        if (same == into.end()) {
            into.push_back(add[i]);
        } else {
            same->specVersion = std::max(same->specVersion, add[i].specVersion);
        }
    }
}

int32_t InstanceExtensions(uint32_t* count, const VkExtensionProperties** extensions) {
    VkExtensionProperties* required{};
    uint32_t required_count{};
    if (!state.configured ||
        !Check("Instance extension query",
               NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(
                   &state.discovery, &required_count, &required)))
        return 0;
    state.instance_extensions.clear();
    Merge(state.instance_extensions, required, required_count);
    // Frame Generation's own needs; without them only DLSS is offered.
    if (NVSDK_NGX_SUCCEED(NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(
            &state.discovery_fg, &required_count, &required)))
        Merge(state.instance_extensions, required, required_count);
    *count = uint32_t(state.instance_extensions.size());
    *extensions = state.instance_extensions.data();
    return 1;
}

int32_t DeviceExtensions(VkInstance instance, VkPhysicalDevice physical, uint32_t* count,
                         const VkExtensionProperties** extensions) {
    if (!state.configured)
        return 0;
    NVSDK_NGX_FeatureRequirement support{};
    if (!Check("Feature requirement query",
               NVSDK_NGX_VULKAN_GetFeatureRequirements(instance, physical, &state.discovery,
                                                       &support)))
        return 0;
    if (support.FeatureSupported != NVSDK_NGX_FeatureSupportResult_Supported) {
        Log(1, "DLSS is not supported on this GPU or driver (code 0x%x)",
            static_cast<unsigned>(support.FeatureSupported));
        return 0;
    }
    VkExtensionProperties* required{};
    uint32_t required_count{};
    if (!Check("Device extension query",
               NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(
                   instance, physical, &state.discovery, &required_count, &required)))
        return 0;
    state.device_extensions.clear();
    Merge(state.device_extensions, required, required_count);
    NVSDK_NGX_FeatureRequirement fg_support{};
    state.fg_device_supported =
        NVSDK_NGX_SUCCEED(NVSDK_NGX_VULKAN_GetFeatureRequirements(instance, physical,
                                                                  &state.discovery_fg,
                                                                  &fg_support)) &&
        fg_support.FeatureSupported == NVSDK_NGX_FeatureSupportResult_Supported &&
        NVSDK_NGX_SUCCEED(NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(
            instance, physical, &state.discovery_fg, &required_count, &required));
    if (state.fg_device_supported) {
        Merge(state.device_extensions, required, required_count);
    } else {
        Log(0, "Frame Generation is not supported on this GPU or driver (code 0x%x)",
            static_cast<unsigned>(fg_support.FeatureSupported));
    }
    *count = uint32_t(state.device_extensions.size());
    *extensions = state.device_extensions.data();
    return 1;
}

int32_t NeuralInstanceExtensions(uint32_t* count, const VkExtensionProperties** extensions) {
    if (!state.nr_requested || !count || !extensions || !state.nr_problem.empty())
        return 0;
    VkExtensionProperties* required{};
    uint32_t required_count{};
    const auto result = NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(
        &state.discovery_nr, &required_count, &required);
    if (!Check("DLSS-NR instance extension query", result)) {
        state.nr_problem = "NGX could not query DLSS-NR Vulkan instance requirements";
        return 0;
    }
    // Keep this list separate from DLSS and Frame Generation so the caller can omit it entirely
    // when the launcher switch is Off.
    state.nr_instance_extensions.clear();
    if (required_count)
        state.nr_instance_extensions.assign(required, required + required_count);
    *count = static_cast<uint32_t>(state.nr_instance_extensions.size());
    *extensions = state.nr_instance_extensions.data();
    return 1;
}

int32_t NeuralDeviceExtensions(VkInstance instance, VkPhysicalDevice physical, uint32_t* count,
                               const VkExtensionProperties** extensions) {
    if (!state.nr_requested || !count || !extensions || !state.nr_problem.empty())
        return 0;
    NVSDK_NGX_FeatureRequirement support{};
    const auto support_result = NVSDK_NGX_VULKAN_GetFeatureRequirements(
        instance, physical, &state.discovery_nr, &support);
    if (NVSDK_NGX_FAILED(support_result)) {
        Check("DLSS-NR feature 18 requirement query", support_result);
        if (support_result == NVSDK_NGX_Result_FAIL_NotImplemented) {
            // Some NGX feature-18 runtimes do not implement the generic requirement query.
            // The Vulkan reference uses these optional extensions and confirms actual support
            // with NGX initialization and CreateFeature(18), so keep that safe fallback path.
            state.nr_device_extensions.clear();
            state.nr_device_supported = true;
            *count = 0;
            *extensions = nullptr;
            Log(1, "DLSS-NR: requirements query is not implemented; continuing with optional "
                   "reference Vulkan extensions and checking support at feature creation");
            return 1;
        }
        if (support_result == NVSDK_NGX_Result_FAIL_OutOfDate) {
            state.nr_problem =
                "NGX returned OutOfDate (0xBAD0000C): the NVIDIA driver or DLSS-NR feature library needs a newer compatible version";
        } else {
            char problem[128]{};
            std::snprintf(problem, sizeof(problem),
                          "NGX feature 18 requirement query failed (0x%08X)",
                          static_cast<unsigned>(support_result));
            state.nr_problem = problem;
        }
        Log(1, "DLSS-NR: unsupported: %s", state.nr_problem.c_str());
        return 0;
    }
    if (support.FeatureSupported != NVSDK_NGX_FeatureSupportResult_Supported) {
        char problem[160]{};
        std::snprintf(problem, sizeof(problem),
                      "NGX reports feature 18 unsupported (capability code 0x%X)",
                      static_cast<unsigned>(support.FeatureSupported));
        state.nr_problem = problem;
        Log(1, "DLSS-NR: unsupported: %s", state.nr_problem.c_str());
        return 0;
    }
    VkExtensionProperties* required{};
    uint32_t required_count{};
    const auto extension_result = NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(
        instance, physical, &state.discovery_nr, &required_count, &required);
    if (!Check("DLSS-NR device extension query", extension_result)) {
        if (extension_result == NVSDK_NGX_Result_FAIL_NotImplemented) {
            state.nr_device_extensions.clear();
            state.nr_device_supported = true;
            *count = 0;
            *extensions = nullptr;
            Log(1, "DLSS-NR: device-extension query is not implemented; checking optional "
                   "reference extensions and actual support at feature creation");
            return 1;
        }
        state.nr_problem = "NGX could not query DLSS-NR Vulkan device requirements";
        return 0;
    }
    state.nr_device_extensions.clear();
    if (required_count)
        state.nr_device_extensions.assign(required, required + required_count);
    state.nr_device_supported = true;
    *count = static_cast<uint32_t>(state.nr_device_extensions.size());
    *extensions = state.nr_device_extensions.data();
    Log(0, "DLSS-NR: NGX feature 18 requirements passed; Vulkan device extensions must be enabled");
    return 1;
}

void FailNeural(const char* reason) {
    state.nr_available = false;
    state.nr_running = false;
    state.nr_problem = reason ? reason : "NGX Neural Rendering failed";
    Log(1, "DLSS-NR: %s", state.nr_problem.c_str());
}

int32_t Initialize(VkInstance instance, VkPhysicalDevice physical, VkDevice device,
                   PFN_vkGetInstanceProcAddr get_instance_proc,
                   PFN_vkGetDeviceProcAddr get_device_proc) {
    if (!state.configured || state.initialized)
        return 0;
    if (!Check("NGX initialization",
               NVSDK_NGX_VULKAN_Init_with_ProjectID(
                   ProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, EngineVersion,
                   state.data_directory.c_str(), instance, physical, device, get_instance_proc,
                   get_device_proc, &state.common)))
        return 0;
    state.initialized = true;
    state.device = device;
    const bool capabilities_ready = Check(
        "Capability query", NVSDK_NGX_VULKAN_GetCapabilityParameters(&state.capabilities));
    int available{}, needs_driver{};
    if (capabilities_ready) {
        NVSDK_NGX_Parameter_GetI(state.capabilities, NVSDK_NGX_Parameter_SuperSampling_Available,
                                 &available);
        NVSDK_NGX_Parameter_GetI(state.capabilities,
                                 NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needs_driver);
    }
    state.dlss_available = capabilities_ready && available && !needs_driver;
    if (needs_driver)
        Log(1, "DLSS Super Resolution needs a newer NVIDIA driver");
    else if (!state.dlss_available)
        Log(1, "DLSS Super Resolution is not available on this system");
    state.nr_available = state.nr_requested && state.nr_device_supported;
    if (state.nr_available)
        Log(0, "DLSS-NR: NGX initialized; feature 18 can be created (not active until evaluation succeeds)");
    else if (state.nr_requested && state.nr_problem.empty())
        FailNeural("NGX Neural Rendering feature 18 was not available at device initialization");
    int fg_available{}, fg_needs_driver{};
    unsigned fg_max{};
    if (capabilities_ready) {
        NVSDK_NGX_Parameter_GetI(state.capabilities, NVSDK_NGX_Parameter_FrameGeneration_Available,
                                 &fg_available);
        NVSDK_NGX_Parameter_GetI(state.capabilities,
                                 NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver,
                                 &fg_needs_driver);
        if (NVSDK_NGX_FAILED(NVSDK_NGX_Parameter_GetUI(
                state.capabilities, NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, &fg_max)))
            fg_max = 1;
    }
    if (state.fg_device_supported && capabilities_ready && fg_available) {
        state.fg_max_count = static_cast<int32_t>(std::clamp(fg_max, 1u, 3u));
        Log(0, "Frame Generation available (up to %dx)", state.fg_max_count + 1);
    } else if (fg_needs_driver) {
        Log(1, "Frame Generation needs a newer NVIDIA driver");
    }
    return state.dlss_available || state.nr_available;
}

int32_t SuperSamplingAvailable() {
    return state.initialized && state.dlss_available;
}

int32_t NeuralAvailable() {
    return state.nr_requested && state.initialized && state.nr_available;
}

const char* NeuralProblem() {
    return state.nr_problem.empty() ? nullptr : state.nr_problem.c_str();
}

void NeuralRelease() {
    if (state.nr_feature) {
        NVSDK_NGX_VULKAN_ReleaseFeature(state.nr_feature);
        state.nr_feature = nullptr;
    }
    if (state.nr_parameters) {
        NVSDK_NGX_VULKAN_DestroyParameters(state.nr_parameters);
        state.nr_parameters = nullptr;
    }
    state.nr_running = false;
    state.nr_desc = {};
}

int32_t NeuralCreate(VkCommandBuffer command, const BbDlssNrFeature* desc) {
    if (!NeuralAvailable() || !desc || !desc->width || !desc->height)
        return 0;
    NeuralRelease();
    if (!Check("DLSS-NR parameter allocation",
               NVSDK_NGX_VULKAN_GetCapabilityParameters(&state.nr_parameters)) ||
        !state.nr_parameters) {
        FailNeural("NGX could not allocate DLSS-NR parameters");
        return 0;
    }
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "DLSSNR.Enabled", 1);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "DLSSNR.Width", desc->width);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "DLSSNR.Height", desc->height);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "CreationNodeMask", 1);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "VisibilityNodeMask", 1);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "DLSSNR.Hint.Render.Preset", 0);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "DLSSNR.UICorrection", 1);
    NVSDK_NGX_Parameter_SetVoidPointer(state.nr_parameters, "DLSSNR.ControlMask", nullptr);
    const auto result = NVSDK_NGX_VULKAN_CreateFeature1(
        state.device, command, static_cast<NVSDK_NGX_Feature>(18), state.nr_parameters,
        &state.nr_feature);
    if (!Check("DLSS-NR feature 18 creation", result) || !state.nr_feature) {
        state.nr_feature = nullptr;
        if (result == NVSDK_NGX_Result_FAIL_UnableToInitializeFeature) {
            FailNeural("NGX returned UnableToInitializeFeature (0xBAD0000B): the DLSS-NR feature library could not be found or initialized; check nvngx_dlssnr.dll and driver compatibility");
        } else if (result == NVSDK_NGX_Result_FAIL_OutOfDate) {
            FailNeural("NGX returned OutOfDate (0xBAD0000C): the NVIDIA driver or DLSS-NR feature library needs a newer compatible version");
        } else if (result == NVSDK_NGX_Result_FAIL_NotImplemented) {
            FailNeural("NGX returned NotImplemented (0xBAD00012): the current runtime or driver does not implement DLSS-NR feature 18");
        } else {
            char problem[128]{};
            std::snprintf(problem, sizeof(problem),
                          "NGX could not create feature 18 (0x%08X); see the NGX/driver log",
                          static_cast<unsigned>(result));
            FailNeural(problem);
        }
        NeuralRelease();
        return 0;
    }
    state.nr_desc = *desc;
    Log(0, "DLSS-NR: created one Vulkan pass at %ux%u", desc->width, desc->height);
    return 1;
}

NVSDK_NGX_Resource_VK Wrap(const BbDlssImage& image, bool writable);

int32_t NeuralEvaluate(VkCommandBuffer command, const BbDlssNrEvaluate* evaluate) {
    if (!NeuralAvailable() || !state.nr_feature || !state.nr_parameters || !evaluate)
        return 0;
    if (evaluate->width != state.nr_desc.width || evaluate->height != state.nr_desc.height) {
        FailNeural("DLSS-NR render size changed without recreating the feature");
        return 0;
    }
    auto color = Wrap(evaluate->color, false);
    auto depth = Wrap(evaluate->depth, false);
    auto motion = Wrap(evaluate->motion, false);
    auto output = Wrap(evaluate->output, true);
    NVSDK_NGX_Parameter_SetVoidPointer(state.nr_parameters, "DLSSNR.Color", &color);
    NVSDK_NGX_Parameter_SetVoidPointer(state.nr_parameters, "DLSSNR.Depth", &depth);
    NVSDK_NGX_Parameter_SetVoidPointer(state.nr_parameters, "DLSSNR.MVec", &motion);
    NVSDK_NGX_Parameter_SetVoidPointer(state.nr_parameters, "DLSSNR.Output", &output);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "DLSSNR.Enabled", 1);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "DLSSNR.Width", evaluate->width);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "DLSSNR.Height", evaluate->height);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "DLSSNR.DepthInverted",
                              evaluate->depth_inverted ? 1u : 0u);
    NVSDK_NGX_Parameter_SetUI(state.nr_parameters, "DLSSNR.Reset", evaluate->reset ? 1u : 0u);
    NVSDK_NGX_Parameter_SetF(state.nr_parameters, "DLSSNR.MVecScaleX", evaluate->motion_scale_x);
    NVSDK_NGX_Parameter_SetF(state.nr_parameters, "DLSSNR.MVecScaleY", evaluate->motion_scale_y);
    NVSDK_NGX_Parameter_SetVoidPointer(state.nr_parameters, "DLSSNR.ControlMask", nullptr);
    const auto result = NVSDK_NGX_VULKAN_EvaluateFeature(command, state.nr_feature,
                                                         state.nr_parameters, nullptr);
    if (!Check("DLSS-NR evaluation", result)) {
        FailNeural("NGX rejected the DLSS-NR frame inputs; the game image was left unchanged");
        return 0;
    }
    state.nr_running = true;
    return 1;
}

void ReleaseFeature() {
    if (state.feature) {
        NVSDK_NGX_VULKAN_ReleaseFeature(state.feature);
        state.feature = nullptr;
    }
    if (state.parameters) {
        NVSDK_NGX_VULKAN_DestroyParameters(state.parameters);
        state.parameters = nullptr;
    }
}

int32_t CreateFeature(VkCommandBuffer command, const BbDlssFeature* desc) {
    if (!state.initialized || !state.capabilities || !desc)
        return 0;
    ReleaseFeature();
    if (!Check("Parameter allocation", NVSDK_NGX_VULKAN_AllocateParameters(&state.parameters)))
        return 0;
    // Prefer the transformer-based K preset over NGX's driver-dependent default. A nonzero
    // descriptor value still lets a caller explicitly request another supported preset.
    const uint32_t render_preset =
        desc->preset == NVSDK_NGX_DLSS_Hint_Render_Preset_Default
            ? static_cast<uint32_t>(NVSDK_NGX_DLSS_Hint_Render_Preset_K)
            : desc->preset;
    for (const char* key : {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA,
                            NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
                            NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced,
                            NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
                            NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance,
                            NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraQuality})
        NVSDK_NGX_Parameter_SetUI(state.parameters, key, render_preset);
    static constexpr std::array qualities{
        NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality,
        NVSDK_NGX_PerfQuality_Value_Balanced, NVSDK_NGX_PerfQuality_Value_MaxPerf,
        NVSDK_NGX_PerfQuality_Value_UltraPerformance};
    NVSDK_NGX_DLSS_Create_Params settings{};
    settings.Feature.InWidth = desc->input_width;
    settings.Feature.InHeight = desc->input_height;
    settings.Feature.InTargetWidth = desc->output_width;
    settings.Feature.InTargetHeight = desc->output_height;
    settings.Feature.InPerfQualityValue = qualities[std::clamp(desc->quality, 0, 4)];
    settings.InFeatureCreateFlags =
        NVSDK_NGX_DLSS_Feature_Flags_MVLowRes |
        (desc->depth_inverted ? NVSDK_NGX_DLSS_Feature_Flags_DepthInverted : 0) |
        (desc->hdr ? NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure
                   : 0);
    const auto result = NGX_VULKAN_CREATE_DLSS_EXT1(state.device, command, 1, 1, &state.feature,
                                                   state.parameters, &settings);
    if (!Check("DLSS feature creation", result) || !state.feature) {
        state.feature = nullptr;
        return 0;
    }
    state.feature_desc = *desc;
    Log(0, "DLSS %ux%u -> %ux%u, quality %d, preset %s (%u)%s", desc->input_width,
        desc->input_height, desc->output_width, desc->output_height, desc->quality,
        render_preset == NVSDK_NGX_DLSS_Hint_Render_Preset_K ? "K" : "custom",
        static_cast<unsigned>(render_preset),
        desc->hdr ? ", HDR input" : "");
    return 1;
}

NVSDK_NGX_Resource_VK Wrap(const BbDlssImage& image, bool writable) {
    return NVSDK_NGX_Create_ImageView_Resource_VK(image.view, image.image, image.range,
                                                  image.format, image.width, image.height,
                                                  writable);
}

int32_t Evaluate(VkCommandBuffer command, const BbDlssEvaluate* evaluate) {
    if (!state.feature || !state.parameters || !evaluate)
        return 0;
    auto color = Wrap(evaluate->color, false);
    auto depth = Wrap(evaluate->depth, false);
    auto motion = Wrap(evaluate->motion, false);
    auto output = Wrap(evaluate->output, true);
    NVSDK_NGX_VK_DLSS_Eval_Params parameters{};
    parameters.Feature.pInColor = &color;
    parameters.Feature.pInOutput = &output;
    parameters.Feature.InSharpness = evaluate->sharpness;
    parameters.pInDepth = &depth;
    parameters.pInMotionVectors = &motion;
    parameters.InRenderSubrectDimensions = {state.feature_desc.input_width,
                                            state.feature_desc.input_height};
    parameters.InJitterOffsetX = evaluate->jitter_x;
    parameters.InJitterOffsetY = evaluate->jitter_y;
    parameters.InReset = evaluate->reset;
    parameters.InMVScaleX = parameters.InMVScaleY = 1.0f;
    parameters.InPreExposure = parameters.InExposureScale = 1.0f;
    parameters.InFrameTimeDeltaInMsec = evaluate->frame_ms;
    return Check("DLSS evaluation", NGX_VULKAN_EVALUATE_DLSS_EXT(command, state.feature,
                                                                state.parameters, &parameters))
               ? 1
               : 0;
}

int32_t FrameGenMaxCount() {
    return state.initialized ? state.fg_max_count : 0;
}

void FrameGenRelease() {
    if (state.fg_feature) {
        NVSDK_NGX_VULKAN_ReleaseFeature(state.fg_feature);
        state.fg_feature = nullptr;
    }
    if (state.fg_parameters) {
        NVSDK_NGX_VULKAN_DestroyParameters(state.fg_parameters);
        state.fg_parameters = nullptr;
    }
}

int32_t FrameGenCreate(VkCommandBuffer command, const BbDlssgFeature* desc) {
    if (!state.initialized || state.fg_max_count < 1 || !desc)
        return 0;
    FrameGenRelease();
    if (!Check("Frame Generation parameter allocation",
               NVSDK_NGX_VULKAN_AllocateParameters(&state.fg_parameters)))
        return 0;
    // Depth and motion vectors are smaller than the backbuffer (the game's own size).
    NVSDK_NGX_Parameter_SetUI(state.fg_parameters, NVSDK_NGX_DLSSG_Parameter_Width, desc->width);
    NVSDK_NGX_Parameter_SetUI(state.fg_parameters, NVSDK_NGX_DLSSG_Parameter_Height, desc->height);
    NVSDK_NGX_Parameter_SetUI(state.fg_parameters, NVSDK_NGX_DLSSG_Parameter_InternalWidth,
                              desc->render_width);
    NVSDK_NGX_Parameter_SetUI(state.fg_parameters, NVSDK_NGX_DLSSG_Parameter_InternalHeight,
                              desc->render_height);
    NVSDK_NGX_Parameter_SetUI(state.fg_parameters, NVSDK_NGX_DLSSG_Parameter_DynamicResolution, 0);
    NVSDK_NGX_DLSSG_Create_Params settings{};
    settings.Width = desc->width;
    settings.Height = desc->height;
    settings.NativeBackbufferFormat = static_cast<unsigned>(desc->format);
    settings.RenderWidth = desc->render_width;
    settings.RenderHeight = desc->render_height;
    const auto result = NGX_VK_CREATE_DLSSG(command, 1, 1, &state.fg_feature,
                                            state.fg_parameters, &settings);
    if (!Check("Frame Generation feature creation", result) || !state.fg_feature) {
        state.fg_feature = nullptr;
        return 0;
    }
    state.fg_desc = *desc;
    Log(0, "Frame Generation %ux%u (depth and motion %ux%u)", desc->width, desc->height,
        desc->render_width, desc->render_height);
    return 1;
}

// Row-major, row vectors (D3D style: clip = view * m), depth 0 at the near plane.
void Perspective(float (&m)[4][4], float fov, float aspect, float near_z, float far_z) {
    std::memset(m, 0, sizeof(m));
    const float y = 1.0f / std::tan(fov * 0.5f);
    m[0][0] = y / aspect;
    m[1][1] = y;
    m[2][2] = far_z / (far_z - near_z);
    m[2][3] = 1.0f;
    m[3][2] = -near_z * far_z / (far_z - near_z);
}

void Inverse(float (&out)[4][4], const float (&m)[4][4]) {
    // Of the perspective matrix above.
    std::memset(out, 0, sizeof(out));
    out[0][0] = 1.0f / m[0][0];
    out[1][1] = 1.0f / m[1][1];
    out[2][3] = 1.0f / m[3][2];
    out[3][2] = 1.0f;
    out[3][3] = -m[2][2] / m[3][2];
}

void Identity(float (&m)[4][4]) {
    std::memset(m, 0, sizeof(m));
    for (int i = 0; i < 4; ++i)
        m[i][i] = 1.0f;
}

int32_t FrameGenEvaluate(VkCommandBuffer command, const BbDlssgEvaluate* evaluate) {
    if (!state.fg_feature || !state.fg_parameters || !evaluate)
        return 0;
    auto backbuffer = Wrap(evaluate->backbuffer, false);
    auto depth = Wrap(evaluate->depth, false);
    auto motion = Wrap(evaluate->motion, false);
    auto output = Wrap(evaluate->output, true);
    NVSDK_NGX_VK_DLSSG_Eval_Params resources{};
    resources.pBackbuffer = &backbuffer;
    resources.pDepth = &depth;
    resources.pMVecs = &motion;
    resources.pOutputInterpFrame = &output;
    NVSDK_NGX_Resource_VK hudless{};
    if (evaluate->hudless.image != VK_NULL_HANDLE) {
        hudless = Wrap(evaluate->hudless, false);
        resources.pHudless = &hudless;
    }
    NVSDK_NGX_DLSSG_Opt_Eval_Params options{};
    options.multiFrameCount = evaluate->multi_frame_count;
    options.multiFrameIndex = evaluate->multi_frame_index;
    // The port knows the motion, not the camera: a plausible projection and no camera
    // movement of its own (all motion, the camera's included, is in the vectors).
    const float aspect = float(state.fg_desc.render_width) / float(state.fg_desc.render_height);
    Perspective(options.cameraViewToClip, evaluate->camera_fov, aspect, evaluate->camera_near,
                evaluate->camera_far);
    Inverse(options.clipToCameraView, options.cameraViewToClip);
    Identity(options.clipToLensClip);
    Identity(options.clipToPrevClip);
    Identity(options.prevClipToClip);
    options.jitterOffset[0] = evaluate->jitter_x;
    options.jitterOffset[1] = evaluate->jitter_y;
    options.mvecScale[0] = options.mvecScale[1] = 1.0f;
    options.cameraUp[1] = 1.0f;
    options.cameraRight[0] = 1.0f;
    options.cameraFwd[2] = 1.0f;
    options.cameraNear = evaluate->camera_near;
    options.cameraFar = evaluate->camera_far;
    options.cameraFOV = evaluate->camera_fov;
    options.cameraAspectRatio = aspect;
    options.depthInverted = evaluate->depth_inverted != 0;
    options.cameraMotionIncluded = true;
    // No vector is invalid (0, the zero-initialised value, would mark every still pixel).
    options.motionVectorsInvalidValue = std::numeric_limits<float>::max();
    options.reset = evaluate->reset != 0 && evaluate->multi_frame_index == 1;
    return Check("Frame Generation evaluation",
                 NGX_VK_EVALUATE_DLSSG(command, state.fg_feature, state.fg_parameters,
                                       &resources, &options))
               ? 1
               : 0;
}

void Shutdown() {
    FrameGenRelease();
    ReleaseFeature();
    if (state.nr_requested)
        NeuralRelease();
    if (state.capabilities) {
        NVSDK_NGX_VULKAN_DestroyParameters(state.capabilities);
        state.capabilities = nullptr;
    }
    if (state.initialized) {
        NVSDK_NGX_VULKAN_Shutdown1(state.device);
        state.initialized = false;
        state.device = VK_NULL_HANDLE;
    }
    state.dlss_available = false;
    state.nr_available = false;
    state.nr_device_supported = false;
}

const BbDlssApi api{BBPORT_DLSS_BRIDGE_ABI, Configure,        InstanceExtensions, DeviceExtensions,
                    Initialize,             CreateFeature,    Evaluate,           ReleaseFeature,
                    Shutdown,               FrameGenMaxCount, FrameGenCreate,     FrameGenEvaluate,
                    FrameGenRelease,         SetNeuralEnabled, NeuralInstanceExtensions,
                    NeuralDeviceExtensions,  SuperSamplingAvailable, NeuralAvailable,
                    NeuralProblem,           NeuralCreate, NeuralEvaluate, NeuralRelease};

} // namespace

extern "C" __declspec(dllexport) const BbDlssApi* BbDlssGetApi() {
    return &api;
}
