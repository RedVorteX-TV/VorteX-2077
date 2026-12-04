#include "platform/linux_platform.hpp"

#include <SDL2/SDL.h>
#include <SDL2/SDL_vulkan.h>

#include <mutex>
#include <string>

#include "core/logger.hpp"

namespace cyport::platform {
namespace {
constexpr const char* kTag = "CYP_LNX";

std::mutex g_mtx;
std::vector<std::string> g_ext_storage;
std::vector<const char*> g_exts;
}  // namespace

std::vector<const char*> vk_instance_extensions(ANativeWindow* window) {
    std::lock_guard lk(g_mtx);
    if (!g_exts.empty()) return g_exts;
    unsigned n = 0;
    if (!window || !window->sdl || !SDL_Vulkan_GetInstanceExtensions(window->sdl, &n, nullptr)) {
        CYP_LOGE(kTag, "SDL_Vulkan_GetInstanceExtensions failed: %s", SDL_GetError());
        return {};
    }
    std::vector<const char*> names(n);
    SDL_Vulkan_GetInstanceExtensions(window->sdl, &n, names.data());
    std::string list;
    for (unsigned i = 0; i < n; ++i) {
        g_ext_storage.emplace_back(names[i]);
        list += (i ? ", " : "");
        list += names[i];
    }
    for (const auto& s : g_ext_storage) g_exts.push_back(s.c_str());
    CYP_LOGI(kTag, "Window surface instance extensions: %s (video driver %s)", list.c_str(),
             SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?");
    return g_exts;
}

bool create_vk_surface(ANativeWindow* window, VkInstance instance, VkSurfaceKHR* out) {
    if (!window || !window->sdl || !out) return false;
    if (!SDL_Vulkan_CreateSurface(window->sdl, instance, out)) {
        CYP_LOGE(kTag, "SDL_Vulkan_CreateSurface failed: %s", SDL_GetError());
        *out = VK_NULL_HANDLE;
        return false;
    }
    CYP_LOGI(kTag, "Window surface created (%ux%u)", window->width.load(), window->height.load());
    return true;
}

}  // namespace cyport::platform
