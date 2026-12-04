// Platform layer of the ArmadaOS (Linux ARM64) build. The runtime keeps passing an ANativeWindow* around as on
// Android; on Linux it wraps the SDL2 window the frontend created, and the Vulkan surface is made through SDL
// (Wayland or X11, whatever the session runs).
#pragma once

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <atomic>
#include <cstdint>
#include <vector>

struct SDL_Window;

struct ANativeWindow {
    SDL_Window* sdl = nullptr;
    std::atomic<uint32_t> width{0};
    std::atomic<uint32_t> height{0};
};

namespace cyport::platform {

// Instance extensions the window's surface needs (VK_KHR_surface + VK_KHR_wayland_surface / xlib / xcb).
std::vector<const char*> vk_instance_extensions(ANativeWindow* window);

// Creates the presentation surface of `window` on `instance`. False (logged) on failure.
bool create_vk_surface(ANativeWindow* window, VkInstance instance, VkSurfaceKHR* out);

}  // namespace cyport::platform
