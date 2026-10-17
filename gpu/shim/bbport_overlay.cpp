// SPDX-License-Identifier: GPL-2.0-or-later
#include "bbport_overlay.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <vector>

#include <SDL3/SDL.h>
#include <png.h>
#include <vk_mem_alloc.h>
#include "bbport_settings.h"
#include "imgui.h"
#include "imgui_impl_vulkan.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"

// DejaVu Sans (Cyrillic), embedded (third_party/fonts, Bitstream Vera license).
#ifdef _WIN32
asm(".section .rdata,\"dr\"\n"
    ".balign 16\n"
    ".global bb_font_ttf\n"
    "bb_font_ttf:\n"
    ".incbin \"" BB_FONT_PATH "\"\n"
    ".global bb_font_ttf_end\n"
    "bb_font_ttf_end:\n"
    ".text\n");
#else
asm(".section .rodata\n"
    ".balign 16\n"
    ".hidden bb_font_ttf\n"
    ".global bb_font_ttf\n"
    "bb_font_ttf:\n"
    ".incbin \"" BB_FONT_PATH "\"\n"
    ".hidden bb_font_ttf_end\n"
    ".global bb_font_ttf_end\n"
    "bb_font_ttf_end:\n"
    ".previous\n");
#endif
extern "C" const unsigned char bb_font_ttf[];
extern "C" const unsigned char bb_font_ttf_end[];

extern "C" void runtime_restart(void); // bb-probe (probe.c)

namespace BbOverlay {

namespace {

std::mutex imgui_mutex; // the ImGui context: window thread (input) and present thread
bool initialized = false;
std::atomic<bool> menu_open{false};
std::atomic<bool> savedata_open{false};
BbSaveDataDialogRequest savedata_request{};
BbSaveDataDialogResult savedata_result{};
bool savedata_result_ready = false;
bool savedata_confirm_yes = true;
bool savedata_left_stick_x_latched = false;
bool savedata_left_stick_y_latched = false;
bool l3_down = false, r3_down = false;
bool dirty = false; // settings changed while open: saved on close
// The game's text dialog (SetTextEntry), guarded by imgui_mutex.
bool text_entry_active = false;
std::string text_entry_prompt, text_entry_text;
float base_scale = 1.0f;
std::string selected_game_folder;
struct GameIconTexture {
    VmaAllocator allocator{};
    VkDevice device{};
    VkImage image{};
    VmaAllocation allocation{};
    VkImageView view{};
    VkDescriptorSet descriptor{};
    u32 width{}, height{};
};
GameIconTexture game_icon;

void DestroyGameIcon() {
    if (game_icon.descriptor) {
        ImGui_ImplVulkan_RemoveTexture(game_icon.descriptor);
        game_icon.descriptor = VK_NULL_HANDLE;
    }
    if (game_icon.view && game_icon.device) {
        vk::Device{game_icon.device}.destroyImageView(static_cast<VkImageView>(game_icon.view));
        game_icon.view = VK_NULL_HANDLE;
    }
    if (game_icon.image && game_icon.allocation && game_icon.allocator) {
        vmaDestroyImage(game_icon.allocator, game_icon.image, game_icon.allocation);
        game_icon.image = VK_NULL_HANDLE;
        game_icon.allocation = nullptr;
    }
    game_icon.width = game_icon.height = 0;
}

bool LoadGameArtwork(const Vulkan::Instance& instance) {
    if (selected_game_folder.empty()) return false;
    const std::filesystem::path path = std::filesystem::path(selected_game_folder) / "sce_sys" / "pic0.png";
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        std::printf("Overlay: no game artwork at %s\\sce_sys\\pic0.png\n", selected_game_folder.c_str());
        return false;
    }
    const std::streamoff file_size = file.tellg();
    constexpr std::streamoff MaxArtworkBytes = 32 * 1024 * 1024;
    if (file_size <= 0 || file_size > MaxArtworkBytes) {
        std::printf("Overlay: game artwork has invalid size (%lld bytes)\n", static_cast<long long>(file_size));
        return false;
    }
    std::vector<uint8_t> encoded(static_cast<size_t>(file_size));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(encoded.data()), file_size)) {
        std::printf("Overlay: could not read selected game's pic0.png\n");
        return false;
    }

    png_image decoded{};
    decoded.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&decoded, encoded.data(), encoded.size()) ||
        !decoded.width || !decoded.height || decoded.width > 4096 || decoded.height > 4096) {
        png_image_free(&decoded);
        std::printf("Overlay: selected game's pic0.png is not a supported PNG\n");
        return false;
    }
    decoded.format = PNG_FORMAT_RGBA;
    const u32 width = decoded.width, height = decoded.height;
    const VkDeviceSize upload_size = VkDeviceSize(width) * VkDeviceSize(height) * 4;
    std::vector<png_byte> pixels(static_cast<size_t>(upload_size));
    if (!png_image_finish_read(&decoded, nullptr, pixels.data(), 0, nullptr)) {
        png_image_free(&decoded);
        std::printf("Overlay: could not decode selected game's pic0.png\n");
        return false;
    }
    png_image_free(&decoded);
    const vk::Device device = instance.GetDevice();
    game_icon.allocator = instance.GetAllocator();
    game_icon.device = static_cast<VkDevice>(device);

    VkBuffer staging_buffer{};
    VmaAllocation staging_allocation{};
    VmaAllocationInfo staging_info{};
    const VkBufferCreateInfo buffer_info{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = upload_size,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    const VmaAllocationCreateInfo host_allocation_info{
        .flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
    };
    VkResult result = vmaCreateBuffer(game_icon.allocator, &buffer_info, &host_allocation_info,
                                      &staging_buffer, &staging_allocation, &staging_info);
    if (result != VK_SUCCESS || !staging_info.pMappedData) {
        if (staging_buffer) vmaDestroyBuffer(game_icon.allocator, staging_buffer, staging_allocation);
        std::printf("Overlay: could not allocate staging memory for the game icon (%d)\n", result);
        return false;
    }
    std::memcpy(staging_info.pMappedData, pixels.data(), static_cast<size_t>(upload_size));
    result = vmaFlushAllocation(game_icon.allocator, staging_allocation, 0, upload_size);
    if (result != VK_SUCCESS) {
        vmaDestroyBuffer(game_icon.allocator, staging_buffer, staging_allocation);
        std::printf("Overlay: could not flush staging memory for the game icon (%d)\n", result);
        return false;
    }

    const VkImageCreateInfo image_info{
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    const VmaAllocationCreateInfo image_allocation_info{.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
    result = vmaCreateImage(game_icon.allocator, &image_info, &image_allocation_info,
                            &game_icon.image, &game_icon.allocation, nullptr);
    if (result != VK_SUCCESS) {
        vmaDestroyBuffer(game_icon.allocator, staging_buffer, staging_allocation);
        std::printf("Overlay: could not allocate Vulkan image for the game icon (%d)\n", result);
        return false;
    }

    vk::ImageViewCreateInfo view_info{
        .image = static_cast<vk::Image>(game_icon.image),
        .viewType = vk::ImageViewType::e2D,
        .format = vk::Format::eR8G8B8A8Unorm,
        .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
    };
    auto [view_result, view] = device.createImageView(view_info);
    if (view_result != vk::Result::eSuccess) {
        vmaDestroyBuffer(game_icon.allocator, staging_buffer, staging_allocation);
        DestroyGameIcon();
        std::printf("Overlay: could not create game icon image view (%s)\n", vk::to_string(view_result).c_str());
        return false;
    }
    game_icon.view = static_cast<VkImageView>(view);

    const vk::CommandPoolCreateInfo pool_info{
        .flags = vk::CommandPoolCreateFlagBits::eTransient,
        .queueFamilyIndex = instance.GetGraphicsQueueFamilyIndex(),
    };
    auto [pool_result, pool] = device.createCommandPool(pool_info);
    if (pool_result != vk::Result::eSuccess) {
        vmaDestroyBuffer(game_icon.allocator, staging_buffer, staging_allocation);
        DestroyGameIcon();
        std::printf("Overlay: could not create game icon upload command pool (%s)\n", vk::to_string(pool_result).c_str());
        return false;
    }
    const vk::CommandBufferAllocateInfo command_info{
        .commandPool = pool,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = 1,
    };
    auto [command_result, commands] = device.allocateCommandBuffers(command_info);
    if (command_result != vk::Result::eSuccess || commands.empty()) {
        device.destroyCommandPool(pool);
        vmaDestroyBuffer(game_icon.allocator, staging_buffer, staging_allocation);
        DestroyGameIcon();
        std::printf("Overlay: could not allocate game icon upload command buffer (%s)\n", vk::to_string(command_result).c_str());
        return false;
    }
    const vk::CommandBuffer command = commands.front();
    const vk::CommandBufferBeginInfo begin_info{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit};
    result = static_cast<VkResult>(command.begin(begin_info));
    if (result == VK_SUCCESS) {
        const vk::ImageSubresourceRange range{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};
        const vk::ImageMemoryBarrier to_transfer{
            .srcAccessMask = {},
            .dstAccessMask = vk::AccessFlagBits::eTransferWrite,
            .oldLayout = vk::ImageLayout::eUndefined,
            .newLayout = vk::ImageLayout::eTransferDstOptimal,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = static_cast<vk::Image>(game_icon.image),
            .subresourceRange = range,
        };
        command.pipelineBarrier(vk::PipelineStageFlagBits::eTopOfPipe,
                                vk::PipelineStageFlagBits::eTransfer, {}, {}, {}, to_transfer);
        command.copyBufferToImage(static_cast<vk::Buffer>(staging_buffer),
                                  static_cast<vk::Image>(game_icon.image),
                                  vk::ImageLayout::eTransferDstOptimal,
                                  vk::BufferImageCopy{.imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                                                      .imageExtent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1}});
        const vk::ImageMemoryBarrier to_sample{
            .srcAccessMask = vk::AccessFlagBits::eTransferWrite,
            .dstAccessMask = vk::AccessFlagBits::eShaderRead,
            .oldLayout = vk::ImageLayout::eTransferDstOptimal,
            .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = static_cast<vk::Image>(game_icon.image),
            .subresourceRange = range,
        };
        command.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer,
                                vk::PipelineStageFlagBits::eFragmentShader, {}, {}, {}, to_sample);
        result = static_cast<VkResult>(command.end());
    }
    if (result == VK_SUCCESS) {
        const vk::SubmitInfo submit{.commandBufferCount = 1, .pCommandBuffers = &command};
        result = static_cast<VkResult>(instance.GetGraphicsQueue().submit(submit, {}));
        if (result == VK_SUCCESS)
            result = static_cast<VkResult>(instance.GetGraphicsQueue().waitIdle());
    }
    device.freeCommandBuffers(pool, command);
    device.destroyCommandPool(pool);
    vmaDestroyBuffer(game_icon.allocator, staging_buffer, staging_allocation);
    if (result != VK_SUCCESS) {
        DestroyGameIcon();
        std::printf("Overlay: game icon upload failed (%d)\n", result);
        return false;
    }

    game_icon.descriptor = ImGui_ImplVulkan_AddTexture(game_icon.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if (!game_icon.descriptor) {
        DestroyGameIcon();
        std::printf("Overlay: could not register game icon with ImGui\n");
        return false;
    }
    game_icon.width = static_cast<u32>(width);
    game_icon.height = static_cast<u32>(height);
    std::printf("Overlay: loaded selected game's pic0.png (%ux%u) from %s\n",
                game_icon.width, game_icon.height, path.string().c_str());
    return true;
}



// Present rate for the FPS counter.
std::chrono::steady_clock::time_point last_present{};
float frame_ms_avg = 0.0f, last_present_ms = 0.0f;

void SetOpen(bool value) {
    if (menu_open.exchange(value) == value) {
        return;
    }
    ImGui::GetIO().MouseDrawCursor = value;
    if (!value && dirty) {
        dirty = false;
        BbSettings::Save();
    }
}

ImGuiKey KeyFromSdl(SDL_Keycode key) {
    switch (key) {
    case SDLK_TAB: return ImGuiKey_Tab;
    case SDLK_LEFT: return ImGuiKey_LeftArrow;
    case SDLK_RIGHT: return ImGuiKey_RightArrow;
    case SDLK_UP: return ImGuiKey_UpArrow;
    case SDLK_DOWN: return ImGuiKey_DownArrow;
    case SDLK_PAGEUP: return ImGuiKey_PageUp;
    case SDLK_PAGEDOWN: return ImGuiKey_PageDown;
    case SDLK_HOME: return ImGuiKey_Home;
    case SDLK_END: return ImGuiKey_End;
    case SDLK_DELETE: return ImGuiKey_Delete;
    case SDLK_BACKSPACE: return ImGuiKey_Backspace;
    case SDLK_SPACE: return ImGuiKey_Space;
    case SDLK_RETURN: return ImGuiKey_Enter;
    case SDLK_KP_ENTER: return ImGuiKey_KeypadEnter;
    case SDLK_ESCAPE: return ImGuiKey_Escape;
    case SDLK_LCTRL: return ImGuiKey_LeftCtrl;
    case SDLK_RCTRL: return ImGuiKey_RightCtrl;
    case SDLK_LSHIFT: return ImGuiKey_LeftShift;
    case SDLK_RSHIFT: return ImGuiKey_RightShift;
    case SDLK_LALT: return ImGuiKey_LeftAlt;
    case SDLK_RALT: return ImGuiKey_RightAlt;
    default: return ImGuiKey_None;
    }
}

ImGuiKey KeyFromGamepad(u8 button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return ImGuiKey_GamepadFaceDown;
    case SDL_GAMEPAD_BUTTON_EAST: return ImGuiKey_GamepadFaceRight;
    case SDL_GAMEPAD_BUTTON_WEST: return ImGuiKey_GamepadFaceLeft;
    case SDL_GAMEPAD_BUTTON_NORTH: return ImGuiKey_GamepadFaceUp;
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return ImGuiKey_GamepadDpadUp;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return ImGuiKey_GamepadDpadDown;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return ImGuiKey_GamepadDpadLeft;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return ImGuiKey_GamepadDpadRight;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return ImGuiKey_GamepadL1;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return ImGuiKey_GamepadR1;
    case SDL_GAMEPAD_BUTTON_START: return ImGuiKey_GamepadStart;
    case SDL_GAMEPAD_BUTTON_BACK: return ImGuiKey_GamepadBack;
    default: return ImGuiKey_None;
    }
}

float PixelDensity(SDL_WindowID id) {
    SDL_Window* window = SDL_GetWindowFromID(id);
    const float density = window ? SDL_GetWindowPixelDensity(window) : 1.0f;
    return density > 0.0f ? density : 1.0f;
}

// Marks the settings dirty when a widget changed them.
template <typename T>
void Store(std::atomic<T>& target, T value, bool changed) {
    if (changed) {
        target = value;
        dirty = true;
    }
}

void Checkbox(const char* label, std::atomic<bool>& value) {
    bool v = value;
    Store(value, v, ImGui::Checkbox(label, &v));
}

void Slider(const char* label, std::atomic<float>& value, float lo, float hi) {
    float v = value;
    Store(value, v, ImGui::SliderFloat(label, &v, lo, hi, "%.2f"));
}

void Hint(const char* text) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void Menu() {
    auto& s = BbSettings::Get();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + 40.0f * base_scale,
                                   viewport->WorkPos.y + 40.0f * base_scale),
                            ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(620.0f * base_scale, 0.0f), ImGuiCond_Appearing);
    bool keep_open = true;
    if (!ImGui::Begin("Bloodborne — настройки  (Insert / L3+R3)", &keep_open,
                      ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    ImGui::Text("%.0f FPS  (%.1f мс)", frame_ms_avg > 0.0f ? 1000.0f / frame_ms_avg : 0.0f,
                frame_ms_avg);

    ImGui::SeparatorText("Временной апскейлер");
    static const char* upscalers[] = {"Выкл", "FSR 3.1", "FSR 4 (INT8)", "FSR 4.1.1 (INT8)",
                                     "TAA (нативное сглаживание)", "DLSS (NVIDIA RTX)"};
    static const char* later[] = {"XeSS"};
    int upscaler = s.upscaler;
    if (ImGui::BeginCombo("Апскейлер", upscalers[upscaler])) {
        for (int i = 0; i < BbSettings::UpscalerCount; ++i) {
            const bool supported = i == BbSettings::UpscalerFsr4 ? s.fsr4_supported.load()
                : i == BbSettings::UpscalerFsr411 ? s.fsr411_supported.load()
                : i == BbSettings::UpscalerDlss   ? s.dlss_supported.load() : true;
            ImGui::BeginDisabled(!supported);
            if (ImGui::Selectable(upscalers[i], i == upscaler)) {
                Store(s.upscaler, i, true);
            }
            ImGui::EndDisabled();
            if (!supported) {
                ImGui::SameLine();
                ImGui::TextDisabled("— не поддерживается видеокартой");
            }
        }
        for (const char* name : later) {
            ImGui::BeginDisabled();
            ImGui::Selectable(name, false);
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextDisabled("— в работе");
        }
        ImGui::EndCombo();
    }
    if (const char* problem = s.dlss_problem.load(); problem && upscaler == BbSettings::UpscalerDlss) {
        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.3f, 1.0f), "DLSS: %s", problem);
    }
    if (const char* problem = s.fsr4_problem.load()) {
        ImGui::PushTextWrapPos();
        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.3f, 1.0f), "FSR 4 недоступен: %s", problem);
        if (!BbSettings::IsFsr4(s.upscaler))
            ImGui::TextUnformatted("Активен режим, выбранный выше. FSR 4 можно выбрать снова.");
        ImGui::PopTextWrapPos();
    }
    if (BbSettings::IsFsr4(s.upscaler)) {
        if (s.upscaler == BbSettings::UpscalerFsr411) {
            Hint("FSR 4.1.1 в режиме INT8: модель из DLL AMD 4.1.1, воспроизведённая в Vulkan "
                 "(результат совпадает с DLL). Одна модель для Native..Performance и отдельная "
                 "для Ultra Performance. Ассеты: tools/fsr4cap/build_assets.sh (нужны DLL и Proton).");
        } else {
            Hint("FSR 4 в режиме INT8 (модель v07 из исходников AMD FidelityFX SDK). Качество выше, "
                 "чем у FSR 3.1, но проход тяжелее. Смена пресета пересобирает модель (короткая "
                 "пауза). Ассеты: tools/fetch_fsr4_assets.sh.");
        }
        Checkbox("FSR 4: авто-экспозиция", s.fsr4_auto_exposure);
        Checkbox("FSR 4: обратный знак jitter", s.fsr4_invert_jitter);
        Hint("Проверка при гостинге: сеть FSR 4 нормирует цвет по экспозиции и по ней решает, "
             "когда отбросить прошлые кадры. Меняются сразу, без перезапуска.");
    }
    const bool upscaler_on = s.upscaler != BbSettings::UpscalerOff;
    const bool taa = s.upscaler == BbSettings::UpscalerTaa;
    ImGui::BeginDisabled(!upscaler_on);
    ImGui::BeginDisabled(taa);
    int preset = taa ? BbSettings::NativeAA : s.preset.load();
    char preset_label[64];
    std::snprintf(preset_label, sizeof(preset_label), "%s (x%.1f)", BbSettings::PresetName(preset),
                  BbSettings::PresetScale(preset));
    if (ImGui::BeginCombo("Пресет", preset_label)) {
        for (int i = 0; i < BbSettings::PresetCount; ++i) {
            char label[64];
            const float scale = BbSettings::PresetScale(i);
            const int output = s.output_res;
            std::snprintf(label, sizeof(label), "%s (x%.1f, рендер %dx%d)",
                          BbSettings::PresetName(i), scale,
                          int(std::lround(BbSettings::OutputWidths[output] / scale / 2) * 2),
                          int(std::lround(BbSettings::OutputHeights[output] / scale / 2) * 2));
            if (ImGui::Selectable(label, i == preset)) {
                Store(s.preset, i, true);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (taa) {
        ImGui::TextWrapped("TAA сглаживает сцену в разрешении вывода, без модели FSR и апскейлинга. "
                           "Сохранённый пресет FSR восстановится при выборе FSR.");
    }
    ImGui::Text("Активный рендер сцены: %d x %d", s.active_render_width.load(),
                s.active_render_height.load());
    if (BbSettings::FixedRenderSession()) {
        ImGui::Text("Пресет при запуске: %s", BbSettings::PresetName(s.startup_preset));
        if (const char* automatic = std::getenv("BB_AUTO_RENDER_RES");
            automatic && automatic[0] == '1') {
            Hint("При выводе не 1080p вся игра рисуется в разрешении пресета (патч при запуске): "
                 "это быстрее всего на Steam Deck и слабых GPU. Смена пресета или разрешения "
                 "вывода — после перезапуска. Пункт «Смена разрешения на лету» ниже включает "
                 "смену без перезапуска (постобработка тогда остаётся в 1080p, медленнее).");
        } else {
            Hint("BB_RENDER_RES фиксирует размер сцены при запуске. Уберите эту явную переменную "
                 "для смены разрешения и пресетов без перезапуска игры.");
        }
    } else {
        Hint("Native AA: FSR работает как сглаживание. Остальные пресеты уменьшают разрешение "
             "отрисовки сцены относительно вывода. Интерфейс рисуется в разрешении вывода. "
             "Пресет применяется со следующего кадра без перезапуска игры.");
    }
    Checkbox("Резкость (RCAS)", s.sharpen);
    ImGui::BeginDisabled(!s.sharpen);
    Slider("Сила резкости", s.sharpness, 0.0f, 2.0f);
    Hint("До 1 — резкость самого апскейлера (RCAS). Выше 1 добавляется ещё один проход RCAS. "
         "Ctrl+клик по ползунку — ввести точное значение.");
    ImGui::EndDisabled();
    Checkbox("Субпиксельный сдвиг (jitter)", s.jitter);
    Hint("Каждый кадр сцена сдвигается на долю пикселя, и апскейлер собирает из нескольких "
         "кадров больше деталей. Без него получается только сглаживание по истории.");

    ImGui::SeparatorText("Маска реактивности");
    ImGui::BeginDisabled(taa);
    Checkbox("Включить маску", s.reactive);
    Hint("Помечает прозрачные эффекты (частицы, дымку), чтобы апскейлер меньше опирался на "
         "прошлые кадры. Меньше шлейфов за эффектами, но под ними возвращается дрожание.");
    ImGui::BeginDisabled(!s.reactive);
    Slider("Масштаб", s.reactive_scale, 0.0f, 4.0f);
    Slider("Порог", s.reactive_threshold, 0.0f, 1.0f);
    Slider("Максимум", s.reactive_max, 0.0f, 1.0f);
    bool show_mask = s.debug_view == BbSettings::DebugReactive;
    if (ImGui::Checkbox("Показать маску (отладка)", &show_mask)) {
        s.debug_view = show_mask ? BbSettings::DebugReactive : BbSettings::DebugNone;
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    Checkbox("Векторы движения персонажей", s.object_motion);
    Hint("Точные векторы для анимированных объектов: одежда и оружие меньше рассыпаются "
         "при движении. Статичная сцена не получает дополнительный проход. "
         "Изменение применяется после перезапуска игры.");
    bool show_motion = s.debug_view == BbSettings::DebugMotion;
    if (ImGui::Checkbox("Показать векторы движения (отладка)", &show_motion)) {
        s.debug_view = show_motion ? BbSettings::DebugMotion : BbSettings::DebugNone;
    }
    Hint("Красный/зелёный: движение по горизонтали/вертикали (8 пикселей = полная яркость). "
         "Синий: пиксель получил точный вектор объекта, а не только движение камеры. "
         "Движущийся предмет без синего и без красного/зелёного апскейлер считает "
         "неподвижным, отсюда шлейф.");
    ImGui::EndDisabled(); // upscaler off

    ImGui::SeparatorText("Генерация кадров");
    static const char* frame_gens[] = {"Выкл", "FSR 3 (любая видеокарта)",
                                       "DLSS (NVIDIA RTX 40/50)"};
    const int frame_gen = s.frame_gen;
    if (ImGui::BeginCombo("Генерация кадров", frame_gens[frame_gen])) {
        for (int i = 0; i < BbSettings::FrameGenCount; ++i) {
            const bool supported = i != BbSettings::FrameGenDlss || s.dlssg_max_multiplier > 1;
            ImGui::BeginDisabled(!supported);
            if (ImGui::Selectable(frame_gens[i], i == frame_gen)) {
                Store(s.frame_gen, i, true);
            }
            ImGui::EndDisabled();
            if (!supported) {
                ImGui::SameLine();
                ImGui::TextDisabled("— не поддерживается видеокартой");
            }
        }
        ImGui::EndCombo();
    }
    Hint("Кадры между двумя кадрами игры: 60 FPS на экране становятся 120. Нужны представление "
         "Mailbox или Immediate и монитор с такой частотой. Немного добавляет задержку ввода. "
         "Меню и видеоролики не генерируются.");
    const int max_multiplier = s.frame_gen == BbSettings::FrameGenDlss ? s.dlssg_max_multiplier.load() : 2;
    ImGui::BeginDisabled(s.frame_gen == BbSettings::FrameGenOff || max_multiplier <= 2);
    int multiplier = std::min(s.frame_gen_multiplier.load(), max_multiplier);
    if (ImGui::SliderInt("Множитель", &multiplier, 2, std::max(max_multiplier, 2), "%dx")) {
        Store(s.frame_gen_multiplier, multiplier, true);
    }
    ImGui::EndDisabled();
    if (const char* problem = s.frame_gen_problem.load()) {
        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.3f, 1.0f), "%s", problem);
    }

    ImGui::SeparatorText("Разрешение вывода");
    static const char* outputs[] = {"1280 x 720", "1920 x 1080", "2560 x 1440", "3840 x 2160"};
    int output = s.output_res;
    if (ImGui::BeginCombo("Разрешение вывода", outputs[output])) {
        for (int i = 0; i < BbSettings::OutputCount; ++i) {
            if (ImGui::Selectable(outputs[i], i == output)) {
                Store(s.output_res, i, true);
            }
        }
        ImGui::EndCombo();
    }
    if (BbSettings::FixedRenderSession()) {
        Hint("Размер готового кадра и интерфейса. Пресет задаёт размер сцены относительно "
             "вывода: 4K Performance = 1920x1080. Применяется после перезапуска игры.");
    } else {
        Hint("Размер готового кадра и интерфейса меняется на границе следующего кадра. "
             "Пресет задаёт размер сцены относительно вывода: 4K Performance = 1920x1080. "
             "Смена размера сбрасывает историю FSR и может вызвать короткую паузу.");
    }
    static const char* live_modes[] = {"Авто (по видеокарте)", "Выключена (быстрее)", "Включена"};
    int live = s.live_resolution + 1;
    if (ImGui::BeginCombo("Смена разрешения на лету", live_modes[live])) {
        for (int i = 0; i < 3; ++i) {
            if (ImGui::Selectable(live_modes[i], i == live)) {
                Store(s.live_resolution, i - 1, true);
            }
        }
        ImGui::EndCombo();
    }
    Hint("Включена: разрешение вывода и пресет меняются без перезапуска, но постобработка игры "
         "остаётся в 1080p — на Steam Deck и старых видеокартах это заметно медленнее. "
         "Выключена: всё рисуется в разрешении пресета, смена — через перезапуск. Авто включает "
         "её на мощных дискретных видеокартах. Применяется после перезапуска игры.");
    ImGui::SeparatorText("Эффекты игры (после перезапуска)");
    static const char* lods[] = {"Максимальная (-2)", "Как в игре", "Ниже (1)", "Минимальная (2)"};
    static constexpr int lod_values[] = {-2, 0, 1, 2};
    int lod_index = 1;
    for (int i = 0; i < 4; ++i) {
        if (lod_values[i] == s.model_lod) lod_index = i;
    }
    if (ImGui::BeginCombo("Детализация моделей", lods[lod_index])) {
        for (int i = 0; i < 4; ++i) {
            if (ImGui::Selectable(lods[i], i == lod_index)) {
                Store(s.model_lod, lod_values[i], true);
            }
        }
        ImGui::EndCombo();
    }
    for (int e = 0; e < BbSettings::EffectCount; ++e) {
        Checkbox(BbSettings::Effects[e].label, s.effects[e]);
    }
    Hint("Эффекты включаются и выключаются патчами игры при запуске (patches/Bloodborne.xml). "
         "Размытие в движении и тени от динамических источников заметно нагружают GPU.");
    Hint("Свободная камера: удерживайте Cross и нажимайте L3 (клавиатура: Space + Z). "
         "Debug menu: левый touchpad / Tab. Нужны DbgFont14h.ccm и DbgFont14h.tpf "
         "в dvdroot_ps4/font из мода Nexus #253. Правый touchpad: Backspace.");

    bool restart = s.object_motion != s.startup_object_motion ||
                   s.model_lod != s.startup_model_lod ||
                   s.live_resolution != s.startup_live_resolution ||
                   BbSettings::ResolutionNeedsRestart();
    for (int e = 0; e < BbSettings::EffectCount; ++e) {
        restart |= s.effects[e] != s.startup_effects[e];
    }
    if (restart) {
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f),
                           "Изменения применятся после перезапуска игры");
        if (ImGui::Button("Применить и перезапустить игру")) {
            BbSettings::Save();
            runtime_restart();
        }
    }

    ImGui::SeparatorText("Прочее");
    Checkbox("Счётчик FPS в углу", s.show_fps);

    ImGui::Spacing();
    if (ImGui::Button("Закрыть")) {
        keep_open = false;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Настройки сохраняются в uncharted.ini");
    ImGui::End();
    if (!keep_open) {
        SetOpen(false);
    }
}

// The game's text dialog: what is typed, and how to finish (keyboard or controller).
void TextEntryBox() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.42f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(viewport->WorkSize.x * 0.32f, 0.0f),
                                        ImVec2(viewport->WorkSize.x * 0.8f, FLT_MAX));
    ImGui::SetNextWindowBgAlpha(0.92f);
    ImGui::Begin("##text_entry", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::TextColored(ImVec4(0.85f, 0.72f, 0.45f, 1.0f), "%s", text_entry_prompt.c_str());
    ImGui::Separator();
    ImGui::SetWindowFontScale(1.4f);
    ImGui::Text("%s_", text_entry_text.c_str());
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Separator();
    ImGui::TextDisabled("Keyboard: type, Backspace to erase, Enter = OK, Esc = cancel");
    ImGui::TextDisabled("Controller: Cross (A) = OK, Circle (B) = cancel");
    ImGui::End();
}

void FpsCounter() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float pad = 12.0f * base_scale;
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - pad,
                                   viewport->WorkPos.y + pad),
                            ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.5f);
    ImGui::Begin("##fps", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    const auto& s = BbSettings::Get();
    ImGui::Text("%.0f FPS  %.1f мс  %s", frame_ms_avg > 0.0f ? 1000.0f / frame_ms_avg : 0.0f,
                frame_ms_avg,
                s.upscaler == BbSettings::UpscalerFsr3   ? "FSR 3.1"
                : s.upscaler == BbSettings::UpscalerFsr4 ? "FSR 4"
                : s.upscaler == BbSettings::UpscalerFsr411 ? "FSR 4.1.1"
                : s.upscaler == BbSettings::UpscalerTaa ? "TAA"
                : s.upscaler == BbSettings::UpscalerDlss ? "DLSS"
                                                         : "");
    ImGui::End();
}

} // namespace

void SetGameFolder(const std::string& game_folder) {
    std::scoped_lock lock{imgui_mutex};
    selected_game_folder = game_folder;
}

void Init(const Vulkan::Instance& instance, vk::Format format, u32 image_count) {
    std::scoped_lock lock{imgui_mutex};
    if (initialized) {
        return;
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // window positions are not kept
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    io.BackendPlatformName = "bbport";

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.Colors[ImGuiCol_WindowBg].w = 0.92f;

    ImFontConfig font_config;
    font_config.FontDataOwnedByAtlas = false;
    io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(bb_font_ttf),
                                   int(bb_font_ttf_end - bb_font_ttf), 18.0f, &font_config);

    const vk::Instance vk_instance = instance.GetInstance();
    ImGui_ImplVulkan_LoadFunctions(
        instance.ApiVersion(),
        [](const char* name, void* user) {
            return VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr(
                *static_cast<const vk::Instance*>(user), name);
        },
        const_cast<vk::Instance*>(&vk_instance));

    const VkFormat color_format = static_cast<VkFormat>(format);
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = instance.ApiVersion();
    info.Instance = vk_instance;
    info.PhysicalDevice = instance.GetPhysicalDevice();
    info.Device = instance.GetDevice();
    info.QueueFamily = instance.GetGraphicsQueueFamilyIndex();
    info.Queue = instance.GetGraphicsQueue();
    info.DescriptorPoolSize = 16;
    info.MinImageCount = std::max(image_count, 2u);
    info.ImageCount = std::max(image_count, 2u);
    info.UseDynamicRendering = true;
    info.PipelineInfoMain.PipelineRenderingCreateInfo = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR,
        .colorAttachmentCount = 1,
        .pColorAttachmentFormats = &color_format,
    };
    if (!ImGui_ImplVulkan_Init(&info)) {
        std::printf("Overlay: ImGui Vulkan backend init failed\n");
        ImGui::DestroyContext();
        return;
    }
    initialized = true;
    LoadGameArtwork(instance);
    std::printf("Overlay: menu ready (Insert or L3+R3)\n");
}

void UpdateTextInput(SDL_Window* window) {
    bool want = false;
    {
        std::scoped_lock lock{imgui_mutex};
        want = initialized && menu_open && ImGui::GetIO().WantTextInput;
    }
    if (want != SDL_TextInputActive(window)) {
        if (want) {
            SDL_StartTextInput(window);
        } else {
            SDL_StopTextInput(window);
        }
    }
}

namespace {

void FinishSaveDataDialog(uint32_t button) {
    savedata_result.completed = 1;
    savedata_result.accepted = button == 1;
    savedata_result.selected_index = savedata_request.selected_index;
    savedata_result.button = button;
    savedata_result_ready = true;
    savedata_open = false;
    ImGui::GetIO().MouseDrawCursor = menu_open;
}

void CancelSaveDataDialog() {
    if (savedata_request.view == 2 || savedata_request.button_type == 1) {
        FinishSaveDataDialog(2);
    } else {
        FinishSaveDataDialog(0);
    }
}

void AcceptSaveDataDialog() {
    if (!savedata_open) return;
    if (savedata_request.view == 1) {
        const uint32_t index = savedata_request.selected_index;
        if (index >= savedata_request.item_count) return;
        const bool is_new = (savedata_request.items[index].flags & 1u) != 0;
        if ((savedata_request.disp_type == 1 && !is_new) || savedata_request.disp_type == 3) {
            savedata_request.view = 2;
            savedata_request.button_type = 1;
            savedata_confirm_yes = false;
            std::snprintf(savedata_request.message, sizeof(savedata_request.message), "%s",
                          savedata_request.disp_type == 1
                              ? "Do you want to overwrite the existing saved data?"
                              : "Do you want to delete the selected saved data?");
            return;
        }
        FinishSaveDataDialog(1);
    } else if (savedata_request.view == 2 || savedata_request.button_type == 1) {
        FinishSaveDataDialog(savedata_confirm_yes ? 1u : 2u);
    } else {
        FinishSaveDataDialog(1);
    }
}

void MoveSaveDataSelection(int delta) {
    if (!savedata_open) return;
    if (savedata_request.view == 2 ||
        (savedata_request.view != 1 && savedata_request.button_type == 1)) {
        savedata_confirm_yes = !savedata_confirm_yes;
        return;
    }
    if (!savedata_request.item_count) return;
    int index = static_cast<int>(savedata_request.selected_index) + delta;
    const int count = static_cast<int>(savedata_request.item_count);
    if (index < 0) index = count - 1;
    if (index >= count) index = 0;
    savedata_request.selected_index = static_cast<uint32_t>(index);
}

void SaveDataDialogUi() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float scale = base_scale;
    const ImVec2 margin(22.0f * scale, 22.0f * scale);
    const bool confirmation = savedata_request.view == 2;
    ImVec2 pos(viewport->WorkPos.x + margin.x, viewport->WorkPos.y + margin.y);
    ImVec2 size(std::min(viewport->WorkSize.x - 2.0f * margin.x, 1280.0f * scale),
                std::min(viewport->WorkSize.y - 2.0f * margin.y, 820.0f * scale));
    pos = ImVec2(viewport->WorkPos.x + (viewport->WorkSize.x - size.x) * 0.5f,
                 viewport->WorkPos.y + (viewport->WorkSize.y - size.y) * 0.5f);
    if (confirmation) {
        size = ImVec2(std::min(viewport->WorkSize.x - 2.0f * margin.x, 760.0f * scale),
                      std::min(viewport->WorkSize.y - 2.0f * margin.y, 350.0f * scale));
        pos = ImVec2(viewport->WorkPos.x + (viewport->WorkSize.x - size.x) * 0.5f,
                     viewport->WorkPos.y + (viewport->WorkSize.y - size.y) * 0.5f);
        ImGui::GetBackgroundDrawList()->AddRectFilled(
            viewport->Pos, ImVec2(viewport->Pos.x + viewport->Size.x,
                                  viewport->Pos.y + viewport->Size.y), IM_COL32(0, 0, 0, 170));
    }
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.97f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.025f, 0.025f, 0.03f, 0.97f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 2.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * scale, 14.0f * scale));
    ImGui::Begin("##uncharted_savedata", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::SetWindowFontScale(1.2f);
    ImGui::TextUnformatted(savedata_request.title[0] ? savedata_request.title : "Save Data");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Separator();

    ImGui::BeginChild("##savedata_content", ImVec2(0.0f, -38.0f * scale), false,
                      ImGuiWindowFlags_NoBackground);
    if (savedata_request.view == 1) {
        for (uint32_t i = 0; i < savedata_request.item_count; ++i) {
            ImGui::PushID(static_cast<int>(i));
            const auto& item = savedata_request.items[i];
            const bool clicked = ImGui::Selectable("##save_slot", false,
                ImGuiSelectableFlags_AllowDoubleClick, ImVec2(ImGui::GetContentRegionAvail().x, 78.0f * scale));
            const bool double_clicked = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0);
            if (clicked) savedata_request.selected_index = i;
            const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const bool selected = i == savedata_request.selected_index;
            draw->AddRectFilled(lo, hi, selected ? IM_COL32(38, 43, 52, 255) : IM_COL32(30, 30, 31, 255));
            draw->AddRect(lo, hi, selected ? IM_COL32(48, 139, 255, 255) : IM_COL32(12, 12, 13, 255),
                          2.0f * scale, 0, selected ? 2.0f * scale : 1.0f);
            const float tile_w = 142.0f * scale;
            const ImVec2 icon_lo(lo.x + 8.0f * scale, lo.y + 7.0f * scale);
            const ImVec2 icon_hi(icon_lo.x + tile_w, hi.y - 7.0f * scale);
            draw->AddRectFilled(icon_lo, icon_hi, IM_COL32(8, 8, 9, 255));
            const ImVec2 center((icon_lo.x + icon_hi.x) * 0.5f, (icon_lo.y + icon_hi.y) * 0.5f);
            if (!(item.flags & 1u) && game_icon.descriptor && game_icon.width && game_icon.height) {
                const float image_scale = std::min((icon_hi.x - icon_lo.x) / game_icon.width,
                                                   (icon_hi.y - icon_lo.y) / game_icon.height);
                const ImVec2 image_size(game_icon.width * image_scale, game_icon.height * image_scale);
                const ImVec2 image_lo(center.x - image_size.x * 0.5f, center.y - image_size.y * 0.5f);
                const ImVec2 image_hi(image_lo.x + image_size.x, image_lo.y + image_size.y);
                const ImTextureRef texture{static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(game_icon.descriptor))};
                draw->AddImage(texture, image_lo, image_hi);
            } else {
                draw->AddCircleFilled(center, 22.0f * scale, IM_COL32(157, 143, 105, 255), 32);
                draw->AddCircle(center, 18.0f * scale, IM_COL32(235, 222, 185, 255), 32, 1.0f * scale);
                const char* badge = (item.flags & 1u) ? "NEW" : "SAVE";
                const ImVec2 badge_size = ImGui::CalcTextSize(badge);
                draw->AddText(ImVec2(center.x - badge_size.x * 0.5f, center.y - badge_size.y * 0.5f),
                              IM_COL32(245, 240, 224, 255), badge);
            }
            const float tx = icon_hi.x + 12.0f * scale, ty = lo.y + 6.0f * scale;
            draw->AddText(ImVec2(tx, ty), IM_COL32(232, 234, 238, 255),
                          item.title[0] ? item.title : "Uncharted Save Data");
            if (item.subtitle[0]) draw->AddText(ImVec2(tx, ty + 20.0f * scale),
                IM_COL32(220, 220, 224, 255), item.subtitle);
            char metadata[96];
            std::snprintf(metadata, sizeof(metadata), "%s    %s", item.date, item.size);
            draw->AddText(ImVec2(tx, ty + (item.subtitle[0] ? 40.0f : 22.0f) * scale),
                          IM_COL32(205, 208, 214, 255), metadata);
            if (item.detail[0]) draw->AddText(ImVec2(tx, ty + 58.0f * scale),
                IM_COL32(220, 220, 224, 255), item.detail);
            if (double_clicked) AcceptSaveDataDialog();
            ImGui::Spacing();
            ImGui::PopID();
        }
        if (!savedata_request.item_count) ImGui::TextDisabled("No saved data found.");
    } else {
        ImGui::Spacing();
        if (savedata_request.view == 2 && savedata_request.selected_index < savedata_request.item_count) {
            const auto& item = savedata_request.items[savedata_request.selected_index];
            ImGui::BeginChild("##savedata_selected", ImVec2(-1.0f, 76.0f * scale), true,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            const float content_start = ImGui::GetCursorPosX();
            const float content_width = ImGui::GetContentRegionAvail().x;
            const char* title = item.title[0] ? item.title : "Uncharted Save Data";
            ImGui::SetCursorPosX(content_start +
                std::max(0.0f, (content_width - ImGui::CalcTextSize(title).x) * 0.5f));
            ImGui::TextUnformatted(title);
            char metadata[96];
            std::snprintf(metadata, sizeof(metadata), "%s    %s", item.date, item.size);
            ImGui::SetCursorPosX(content_start +
                std::max(0.0f, (content_width - ImGui::CalcTextSize(metadata).x) * 0.5f));
            ImGui::TextDisabled("%s", metadata);
            ImGui::EndChild();
        }
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 12.0f * scale);
        ImGui::SetWindowFontScale(1.1f);
        const char* message = savedata_request.message[0] ? savedata_request.message : "Continue?";
        const float message_start = ImGui::GetCursorPosX();
        const float message_width = ImGui::CalcTextSize(message, nullptr, false,
                                                        ImGui::GetContentRegionAvail().x).x;
        ImGui::SetCursorPosX(message_start +
            std::max(0.0f, (ImGui::GetContentRegionAvail().x - message_width) * 0.5f));
        ImGui::TextWrapped("%s", message);
        ImGui::SetWindowFontScale(1.0f);
        if (savedata_request.view == 2 || savedata_request.button_type == 1) {
            ImGui::Spacing();
            const float buttons_start = ImGui::GetCursorPosX();
            const float buttons_width = 200.0f * scale + ImGui::GetStyle().ItemSpacing.x;
            ImGui::SetCursorPosX(buttons_start +
                std::max(0.0f, (ImGui::GetContentRegionAvail().x - buttons_width) * 0.5f));
            ImGui::PushStyleColor(ImGuiCol_Button, savedata_confirm_yes
                ? ImVec4(0.10f, 0.30f, 0.52f, 1.0f) : ImVec4(0.12f, 0.12f, 0.14f, 1.0f));
            if (ImGui::Button("Yes", ImVec2(100.0f * scale, 34.0f * scale))) FinishSaveDataDialog(1);
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, !savedata_confirm_yes
                ? ImVec4(0.10f, 0.30f, 0.52f, 1.0f) : ImVec4(0.12f, 0.12f, 0.14f, 1.0f));
            if (ImGui::Button("No", ImVec2(100.0f * scale, 34.0f * scale))) FinishSaveDataDialog(2);
            ImGui::PopStyleColor();
        } else if (savedata_request.button_type == 0 || savedata_request.button_type == 3) {
            if (ImGui::Button("OK", ImVec2(100.0f * scale, 34.0f * scale))) AcceptSaveDataDialog();
        }
    }
    ImGui::EndChild();
    ImGui::Separator();
    ImGui::TextDisabled("D-pad / arrows: select    X / Enter: confirm    O / Esc: back");
    ImGui::SameLine();
    if (savedata_request.view == 1 && savedata_request.item_count) {
        const char* action = savedata_request.disp_type == 1 ? "Save" :
                             savedata_request.disp_type == 2 ? "Load" : "Delete";
        if (ImGui::Button(action)) AcceptSaveDataDialog();
        ImGui::SameLine();
    }
    if (ImGui::Button("Back")) CancelSaveDataDialog();
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

} // namespace

bool HandleEvent(const SDL_Event& event) {
    std::scoped_lock lock{imgui_mutex};
    if (!initialized) {
        return false;
    }
    ImGuiIO& io = ImGui::GetIO();
    if (savedata_open) {
        switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
            if (!event.key.repeat) {
                if (event.key.key == SDLK_UP || event.key.key == SDLK_LEFT) MoveSaveDataSelection(-1);
                else if (event.key.key == SDLK_DOWN || event.key.key == SDLK_RIGHT) MoveSaveDataSelection(1);
                else if (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER ||
                         event.key.key == SDLK_SPACE) AcceptSaveDataDialog();
                else if (event.key.key == SDLK_ESCAPE || event.key.key == SDLK_BACKSPACE) CancelSaveDataDialog();
            }
            return true;
        case SDL_EVENT_KEY_UP:
            return true;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
            const u8 button = event.gbutton.button;
            if (button == SDL_GAMEPAD_BUTTON_DPAD_UP || button == SDL_GAMEPAD_BUTTON_DPAD_LEFT ||
                button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) MoveSaveDataSelection(-1);
            else if (button == SDL_GAMEPAD_BUTTON_DPAD_DOWN || button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT ||
                     button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) MoveSaveDataSelection(1);
            else if (button == SDL_GAMEPAD_BUTTON_SOUTH) AcceptSaveDataDialog();
            else if (button == SDL_GAMEPAD_BUTTON_EAST || button == SDL_GAMEPAD_BUTTON_BACK)
                CancelSaveDataDialog();
            return true;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_TEXT_INPUT:
            return true;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            constexpr Sint16 engage = 16000, release = 8000;
            const Sint16 value = event.gaxis.value;
            bool* latched = event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX ? &savedata_left_stick_x_latched
                           : event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY ? &savedata_left_stick_y_latched : nullptr;
            if (latched) {
                if ((value <= -engage || value >= engage) && !*latched) {
                    MoveSaveDataSelection(value < 0 ? -1 : 1);
                    *latched = true;
                } else if (value > -release && value < release) {
                    *latched = false;
                }
            }
            return true;
        }
        case SDL_EVENT_MOUSE_MOTION: {
            const float density = PixelDensity(event.motion.windowID);
            io.AddMousePosEvent(event.motion.x * density, event.motion.y * density);
            return true;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            const int button = event.button.button == SDL_BUTTON_LEFT ? 0 :
                               event.button.button == SDL_BUTTON_RIGHT ? 1 :
                               event.button.button == SDL_BUTTON_MIDDLE ? 2 : -1;
            if (button >= 0) io.AddMouseButtonEvent(button, event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            return true;
        }
        case SDL_EVENT_MOUSE_WHEEL:
            io.AddMouseWheelEvent(event.wheel.x, event.wheel.y);
            return true;
        default:
            return true;
        }
    }
    const bool is_open = menu_open;
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        const bool down = event.type == SDL_EVENT_KEY_DOWN;
        if (down && !event.key.repeat &&
            (event.key.key == SDLK_INSERT || (is_open && event.key.key == SDLK_ESCAPE))) {
            SetOpen(event.key.key == SDLK_INSERT ? !is_open : false);
            return true;
        }
        if (!is_open) {
            return false;
        }
        io.AddKeyEvent(ImGuiMod_Ctrl, (event.key.mod & SDL_KMOD_CTRL) != 0);
        io.AddKeyEvent(ImGuiMod_Shift, (event.key.mod & SDL_KMOD_SHIFT) != 0);
        io.AddKeyEvent(ImGuiMod_Alt, (event.key.mod & SDL_KMOD_ALT) != 0);
        if (const ImGuiKey key = KeyFromSdl(event.key.key); key != ImGuiKey_None) {
            io.AddKeyEvent(key, down);
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        const bool down = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        const u8 button = event.gbutton.button;
        if (button == SDL_GAMEPAD_BUTTON_LEFT_STICK) {
            l3_down = down;
        } else if (button == SDL_GAMEPAD_BUTTON_RIGHT_STICK) {
            r3_down = down;
        }
        if (down && l3_down && r3_down) {
            SetOpen(!is_open);
            return true;
        }
        if (!is_open) {
            return false;
        }
        if (const ImGuiKey key = KeyFromGamepad(button); key != ImGuiKey_None) {
            io.AddKeyEvent(key, down);
        }
        return true;
    }
    case SDL_EVENT_TEXT_INPUT: {
        // Typed characters (Ctrl+click on a slider, a text field): key events alone erase but
        // do not type. SDL sends them while text input is on (UpdateTextInput).
        if (!is_open) {
            return false;
        }
        io.AddInputCharactersUTF8(event.text.text);
        return true;
    }
    case SDL_EVENT_MOUSE_MOTION: {
        if (!is_open) {
            return false;
        }
        const float density = PixelDensity(event.motion.windowID);
        io.AddMousePosEvent(event.motion.x * density, event.motion.y * density);
        return true;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        if (!is_open) {
            return false;
        }
        const int button = event.button.button == SDL_BUTTON_LEFT    ? 0
                           : event.button.button == SDL_BUTTON_RIGHT  ? 1
                           : event.button.button == SDL_BUTTON_MIDDLE ? 2
                                                                      : -1;
        if (button >= 0) {
            io.AddMouseButtonEvent(button, event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
        }
        return true;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        if (!is_open) {
            return false;
        }
        io.AddMouseWheelEvent(event.wheel.x, event.wheel.y);
        return true;
    default:
        return false;
    }
}

bool Visible() {
    return initialized && (menu_open || savedata_open || text_entry_active || BbSettings::Get().show_fps);
}

bool CapturesInput() {
    return menu_open || savedata_open || text_entry_active;
}

void SetTextEntry(bool active, const std::string& prompt, const std::string& text) {
    std::scoped_lock lock{imgui_mutex};
    text_entry_active = active;
    text_entry_prompt = prompt;
    text_entry_text = text;
}

bool SaveDataDialogOpen(const BbSaveDataDialogRequest& request) {
    std::scoped_lock lock{imgui_mutex};
    if (!initialized || savedata_open) return false;
    savedata_request = request;
    savedata_request.item_count = std::min<uint32_t>(savedata_request.item_count, BB_SAVEDATA_DIALOG_MAX_ITEMS);
    if (!savedata_request.item_count) savedata_request.selected_index = 0;
    else if (savedata_request.selected_index >= savedata_request.item_count) savedata_request.selected_index = 0;
    savedata_result = {};
    savedata_result_ready = false;
    savedata_confirm_yes = !(request.view == 2 && request.disp_type == 1);
    savedata_left_stick_x_latched = savedata_left_stick_y_latched = false;
    savedata_open = true;
    ImGui::GetIO().MouseDrawCursor = true;
    return true;
}

bool SaveDataDialogPoll(BbSaveDataDialogResult& result) {
    std::scoped_lock lock{imgui_mutex};
    if (!savedata_result_ready) return false;
    result = savedata_result;
    return true;
}

void SaveDataDialogClose() {
    std::scoped_lock lock{imgui_mutex};
    savedata_open = false;
    savedata_result_ready = false;
    savedata_request = {};
    if (initialized) ImGui::GetIO().MouseDrawCursor = menu_open;
}

// Called for every presented frame: the interval for the FPS readout and BB_FPS_LOG.
void NotePresent() {
    const auto now = std::chrono::steady_clock::now();
    const float ms = std::chrono::duration<float, std::milli>(now - last_present).count();
    last_present = now;
    last_present_ms = ms;
    if (ms > 0.0f && ms < 1000.0f) {
        frame_ms_avg = frame_ms_avg == 0.0f ? ms : frame_ms_avg * 0.95f + ms * 0.05f;
    }
    // BB_FPS_LOG=1: presents per second and the slowest frame, every 5 seconds (test runs).
    static const bool fps_log = [] {
        const char* env = std::getenv("BB_FPS_LOG");
        return env && env[0] == '1';
    }();
    if (fps_log) {
        static auto window_start = now;
        static int frames = 0;
        static float worst = 0.0f;
        ++frames;
        worst = std::max(worst, ms < 1000.0f ? ms : 0.0f);
        const float elapsed = std::chrono::duration<float>(now - window_start).count();
        if (elapsed >= 5.0f) {
            std::printf("Frame rate: %.1f FPS, slowest frame %.1f ms\n", frames / elapsed, worst);
            window_start = now;
            frames = 0;
            worst = 0.0f;
        }
    }
}

void Render(vk::CommandBuffer cmdbuf, vk::ImageView view, vk::Extent2D extent) {
    const float ms = last_present_ms;
    if (!Visible()) {
        return;
    }
    std::scoped_lock lock{imgui_mutex};
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(extent.width), float(extent.height));
    io.DeltaTime = ms > 0.0f && ms < 1000.0f ? ms / 1000.0f : 1.0f / 60.0f;
    // UI scale follows the display height (1080p = 1).
    const float scale = std::max(float(extent.height) / 1080.0f, 0.75f);
    if (std::abs(scale - base_scale) > 0.01f) {
        ImGuiStyle& style = ImGui::GetStyle();
        style.ScaleAllSizes(scale / base_scale);
        style.FontScaleMain = scale;
        base_scale = scale;
    }

    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();
    if (menu_open) {
        Menu();
    }
    if (savedata_open) {
        SaveDataDialogUi();
    }
    if (BbSettings::Get().show_fps && !menu_open && !savedata_open) {
        FpsCounter();
    }
    if (text_entry_active) {
        TextEntryBox();
    }
    ImGui::Render();

    const vk::RenderingAttachmentInfo attachment{
        .imageView = view,
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eLoad,
        .storeOp = vk::AttachmentStoreOp::eStore,
    };
    cmdbuf.beginRendering(vk::RenderingInfo{
        .renderArea = {{0, 0}, extent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &attachment,
    });
    {
        // Font atlas uploads submit to the graphics queue themselves.
        std::scoped_lock submit_lock{Vulkan::Scheduler::submit_mutex};
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmdbuf);
    }
    cmdbuf.endRendering();
}

} // namespace BbOverlay
