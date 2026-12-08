// VorteX 2077: Linux ARM64 (ArmadaOS) frontend of the CyPort runtime.
//
// Takes the place of the Android launcher + GameActivity: reads the settings (config file + command line), opens a
// fullscreen SDL2 window with a Vulkan surface, runs the game on a thread of its own (run_cp2077, the same entry the
// Android JNI bridge calls) and feeds it controller, keyboard and mouse input from the main thread.

#include <SDL2/SDL.h>
#include <SDL2/SDL_vulkan.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>

#include "core/device_info.hpp"
#include "core/logger.hpp"
#include "frameworks/frameworks_core.hpp"
#include "frontend/config.hpp"
#include "frontend/game_picker.hpp"
#include "frontend/updater.hpp"
#include "frontend/input_map.hpp"
#include "game/cp2077_runner.hpp"
#include "graphics/framegen/lsfg_host.hpp"
#include "graphics/metal/metal_api.hpp"
#include "graphics/vulkan/perf_hint.hpp"
#include "platform/linux_platform.hpp"

#ifndef VX_VERSION
#define VX_VERSION "dev"
#endif
#ifndef CYPORT_VERSION
#define CYPORT_VERSION "?"
#endif

extern "C" void darwin_set_reported_memory(uint64_t bytes);  // runtime/darwin/darwin_sysctl_env.cpp

namespace {

namespace fw = cyport::frameworks;
namespace mtl = cyport::gfx::metal;

constexpr const char* kTag = "CYP_LNX";

std::atomic<bool> g_game_done{false};
std::atomic<int> g_game_code{0};

struct GameThreadArgs {
    cyport::game::RunnerConfig cfg;
};

void* game_thread_main(void* p) {
    auto* args = static_cast<GameThreadArgs*>(p);
    const int code = cyport::game::run_cp2077(args->cfg);
    g_game_code.store(code);
    g_game_done.store(true);
    SDL_Event ev{};
    ev.type = SDL_QUIT;
    SDL_PushEvent(&ev);
    return nullptr;
}

bool mkdirs(const std::string& path) {
    std::string cur;
    for (size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') {
            if (!cur.empty() && ::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) return false;
        }
        if (i < path.size()) cur.push_back(path[i]);
    }
    return true;
}

std::string timestamp() {
    char b[32];
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    std::strftime(b, sizeof(b), "%Y%m%d-%H%M%S", &tm);
    return b;
}

// Orderly exit: the pipeline cache and the log reach the disk, then the process ends (as the Android launcher does
// after nativeShutdown: the runtime has no other way to stop the game's threads).
[[noreturn]] void shutdown_and_exit(int code) {
    CYP_LOGI(kTag, "Exit requested: saving the pipeline cache");
    mtl::shutdown_flush();
    SDL_Quit();
    std::fflush(nullptr);
    ::_exit(code);
}

void print_usage() {
    std::printf(
        "VorteX 2077 " VX_VERSION " - Cyberpunk 2077 (macOS build) on Linux ARM64\n"
        "Built on CyPort-Android " CYPORT_VERSION " by K1rAQu (MIT). https://github.com/RedVorteX-TV/VorteX-2077\n\n"
        "Usage: vortex-2077 [options]\n"
        "  --game DIR          folder that holds Cyberpunk2077.app\n"
        "  --data DIR          runtime data (shader cache, settings)\n"
        "  --resolution WxH    resolution the game renders at (default: the display's; scaled to the screen)\n"
        "  --fps-limit N       0 = no limit\n"
        "  --frame-gen N       0 | 2 | 3 (LSFG, needs --lsfg-dll)\n"
        "  --lsfg-dll FILE     your own Lossless.dll (Lossless Scaling)\n"
        "  --ram-mb N          memory the game is told the machine has (0 = real)\n"
        "  --windowed          window instead of fullscreen\n"
        "  --compile-shaders   build the recorded pipelines into the cache and exit\n"
        "  --config FILE       settings file (default ~/.config/vortex-2077/config.ini)\n"
        "  --debug-log         verbose log\n"
        "  --no-update-check   do not look for a new version on GitHub\n"
        "  --big-cores         experiment: game threads only on the big CPU cores (--no-big-cores: off)\n"
        "  --perf-diagnostics  GPU profile, CPU thread load and Vulkan call counts in the log\n"
        "  --version           print the version\n");
}

}  // namespace

int main(int argc, char** argv) {
    cyport::lnx::note_startup_state();  // before anything opens a descriptor (the update restart needs the set)
    // The game parses its own config files with strtod / sscanf: a decimal comma from the user's locale must not
    // reach the C library it runs on (the Android build has no such locales).
    ::setenv("LC_ALL", "C.UTF-8", 1);
    ::setenv("LC_NUMERIC", "C", 1);
    // SDL picks Wayland when the session has it (gamescope / KDE on ArmadaOS), X11 otherwise.
    ::setenv("SDL_VIDEO_WAYLAND_ALLOW_LIBDECOR", "0", 0);

    cyport::lnx::Settings s;
    std::string cfg_path = cyport::lnx::default_config_path();
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--config") && i + 1 < argc) cfg_path = argv[++i];
        if (!std::strcmp(argv[i], "--version")) {
            std::printf("VorteX 2077 %s (CyPort-Android %s)\n", VX_VERSION, CYPORT_VERSION);
            return 0;
        }
        if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h")) {
            print_usage();
            return 0;
        }
    }
    cyport::lnx::load_config(cfg_path, s);
    std::string arg_error;
    if (!cyport::lnx::apply_args(argc, argv, s, arg_error)) {
        std::fprintf(stderr, "%s\n\n", arg_error.c_str());
        print_usage();
        return 2;
    }
    cyport::lnx::write_config_if_missing(cfg_path, s);

    mkdirs(s.data_dir);
    mkdirs(s.log_dir);
    const std::string log_path = s.log_dir + "/cyport-" + timestamp() + ".log";

    // A newer release on GitHub: offered before anything else and before SDL_Init (its message boxes need no
    // initialised SDL), so a restart into the new version starts from a clean process. Does not return when it
    // updates and restarts.
    if (s.check_updates && !s.compile_shaders_only) cyport::lnx::check_for_update(argc, argv, s.log_dir);

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");  // positional A/B/X/Y like a GCController

    // Without the game there is nothing to run. Not where the settings say: look for it (home, ~/Games, SD cards,
    // USB drives), then ask with a folder dialog; the answer is saved in the settings file.
    {
        const std::string exe = s.game_root + "/Cyberpunk2077.app/Contents/MacOS/Cyberpunk2077";
        struct stat st{};
        if (::stat(exe.c_str(), &st) != 0) {
            std::string root = cyport::lnx::resolve_game_root(s.game_root);
            if (root.empty()) root = cyport::lnx::find_game_root_automatically();
            if (root.empty()) root = cyport::lnx::ask_for_game_root(s.game_root);
            if (root.empty()) {
                std::fprintf(stderr, "Game not found: set game_dir (the folder that holds Cyberpunk2077.app) in %s\n",
                             cfg_path.c_str());
                SDL_Quit();
                return 1;
            }
            std::printf("Game found: %s (saved in %s)\n", root.c_str(), cfg_path.c_str());
            s.game_root = root;
            cyport::lnx::save_game_dir(cfg_path, root);
        }
    }

    SDL_DisplayMode dm{};
    SDL_GetDesktopDisplayMode(0, &dm);
    Uint32 flags = SDL_WINDOW_VULKAN | SDL_WINDOW_ALLOW_HIGHDPI;
    int win_w = dm.w > 0 ? dm.w : 1920, win_h = dm.h > 0 ? dm.h : 1080;
    // The game renders at the window's size (CyPort 0.1.271 dropped its own present-time upscaler; on Android the
    // phone's compositor scales the surface). A smaller resolution is scaled to the screen by gamescope.
    const char* xdg = std::getenv("XDG_CURRENT_DESKTOP");
    const bool gamescope = std::getenv("GAMESCOPE_WAYLAND_DISPLAY") || (xdg && std::strstr(xdg, "gamescope"));
    if (s.windowed) {
        flags |= SDL_WINDOW_RESIZABLE;
        win_w = s.game_width ? static_cast<int>(s.game_width) : 1280;
        win_h = s.game_height ? static_cast<int>(s.game_height) : 720;
    } else if (s.game_width && s.game_height && gamescope) {
        // gamescope scales a smaller window to the screen, with Steam's scaling filter (FSR, NIS, ...).
        win_w = static_cast<int>(s.game_width);
        win_h = static_cast<int>(s.game_height);
        flags |= SDL_WINDOW_BORDERLESS;
    } else {
        // On a desktop a mode change is not reliable (the window and the Vulkan surface can disagree on the size):
        // the game renders at the screen's size, and its own resolution scaling (FSR 3, ...) lowers the cost.
        if (s.game_width && s.game_height) {
            std::printf("resolution %ux%u is used in Steam's game mode (gamescope); on the desktop the game uses the "
                        "screen's size\n", s.game_width, s.game_height);
        }
        flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    }
    SDL_Window* win = SDL_CreateWindow("Cyberpunk 2077", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, win_w, win_h,
                                       flags);
    if (!win) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_ShowCursor(SDL_DISABLE);

    // A fullscreen mode change (or the compositor sizing the window) lands a few events later: wait until the
    // drawable size settles, so the game's view and the swapchain start with the same size.
    int dw = 0, dh = 0, stable = 0;
    SDL_Vulkan_GetDrawableSize(win, &dw, &dh);
    for (int i = 0; i < 40 && stable < 4; ++i) {
        SDL_PumpEvents();
        SDL_Delay(25);
        int w = 0, h = 0;
        SDL_Vulkan_GetDrawableSize(win, &w, &h);
        if (w == dw && h == dh) {
            ++stable;
        } else {
            dw = w;
            dh = h;
            stable = 0;
        }
    }
    static ANativeWindow native;
    native.sdl = win;
    native.width.store(static_cast<uint32_t>(dw));
    native.height.store(static_cast<uint32_t>(dh));

    // Settings the Android launcher applies before nativeRunGame.
    mtl::set_present_unlocked(!s.compile_shaders_only && s.unlock_refresh);
    mtl::set_fps_limit(s.compile_shaders_only ? 0 : s.fps_limit);
    mtl::set_low_latency(!s.compile_shaders_only && s.low_latency);
    mtl::set_game_fg(s.game_fg_engine);
    mtl::set_mtlfx_upscaler(s.mtlfx_upscaler);
    cyport::gfx::vk::perf_hint::configure(false, false);  // Android ADPF: not on Linux
    darwin_set_reported_memory(s.ram_mb > 0 ? static_cast<uint64_t>(s.ram_mb) << 20 : 0);
    if (!s.soc_name.empty()) cyport::device::set_soc_brand(s.soc_name.c_str());

    auto* args = new GameThreadArgs();
    auto& cfg = args->cfg;
    cfg.game_root = s.game_root;
    cfg.data_dir = s.data_dir;
    cfg.log_file_path = log_path;
    cfg.window = &native;
    cfg.width = static_cast<uint32_t>(dw);  // the window's drawable size: the swapchain and the game's view
    cfg.height = static_cast<uint32_t>(dh);
    cfg.redirect_stdio_to_log = true;
    cfg.min_log_level = s.debug_log ? cyport::LogLevel::Debug : cyport::LogLevel::Info;
    cfg.pso_warmup_only = s.compile_shaders_only;
    cfg.pso_warmup = s.pso_warmup;
    cfg.perf_diagnostics = s.perf_diagnostics;
    cfg.gpu_breadcrumbs = s.gpu_breadcrumbs;
    if (s.big_cores) cfg.ab_flags |= cyport::game::RunnerConfig::kExpBigCoreAffinity;
    cfg.tu_debug = s.tu_debug;
    cfg.tu_autotune_algo = s.tu_autotune;
    cfg.lsfg_dll = s.compile_shaders_only ? "" : s.lsfg_dll;
    cfg.frame_gen = s.frame_gen;
    cfg.fg_flow_percent = s.fg_flow;
    cfg.fg_performance = s.fg_performance;
    cfg.display_hz = (dm.refresh_rate >= 24 && dm.refresh_rate <= 480) ? static_cast<float>(dm.refresh_rate) : 60.0f;

    std::printf("VorteX 2077 %s (CyPort-Android %s)\n  game %s\n  data %s\n  log  %s\n  display %dx%d @ %.0f Hz, game sees %ux%u\n",
                VX_VERSION, CYPORT_VERSION, cfg.game_root.c_str(), cfg.data_dir.c_str(), log_path.c_str(), dw, dh,
                cfg.display_hz, cfg.width,
                cfg.height);
    std::fflush(stdout);

    // The game's main thread (its run loop) gets a large stack, like a macOS main thread (8 MiB) with headroom.
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 64u << 20);
    pthread_t game_thread;
    if (pthread_create(&game_thread, &attr, game_thread_main, args) != 0) {
        std::fprintf(stderr, "could not start the game thread\n");
        return 1;
    }
    pthread_attr_destroy(&attr);
    pthread_setname_np(game_thread, "cyp-game");

    cyport::lnx::InputState input;
    input.window = win;
    cyport::lnx::open_existing_controllers(input);

    bool running = true;
    auto last_size_check = std::chrono::steady_clock::now();
    while (running) {
        SDL_Event ev;
        while (SDL_WaitEventTimeout(&ev, 8)) {
            switch (ev.type) {
                case SDL_QUIT:
                    running = false;
                    break;
                case SDL_WINDOWEVENT:
                    if (ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                        fw::set_app_focused(true);
                    } else if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                        cyport::lnx::release_all(input);
                        fw::set_app_focused(false);
                    } else if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                        int w = 0, h = 0;
                        SDL_Vulkan_GetDrawableSize(win, &w, &h);
                        if (w > 0 && h > 0 &&
                            (static_cast<uint32_t>(w) != native.width.load() ||
                             static_cast<uint32_t>(h) != native.height.load())) {
                            native.width.store(static_cast<uint32_t>(w));
                            native.height.store(static_cast<uint32_t>(h));
                            mtl::surface_resized(static_cast<uint32_t>(w), static_cast<uint32_t>(h));
                        }
                    }
                    break;
                default:
                    if (cyport::lnx::handle_input_event(input, ev) == cyport::lnx::InputAction::kQuit) running = false;
                    break;
            }
            if (!running) break;
        }
        cyport::lnx::update_mouse_mode(input);
        if (cyport::lnx::poll_hotkeys(input) == cyport::lnx::InputAction::kQuit) running = false;
        if (g_game_done.load()) running = false;
        const auto now = std::chrono::steady_clock::now();
        if (now - last_size_check > std::chrono::seconds(1)) {
            last_size_check = now;
            if (dm.refresh_rate == 0) {
                SDL_DisplayMode cur{};
                if (SDL_GetCurrentDisplayMode(0, &cur) == 0 && cur.refresh_rate >= 24) {
                    cyport::gfx::framegen::set_display_hz(static_cast<float>(cur.refresh_rate));
                }
            }
        }
    }

    if (g_game_done.load()) {
        const int code = g_game_code.load();
        std::printf("VorteX 2077: the game returned %d (log: %s)\n", code, log_path.c_str());
        SDL_Quit();
        std::fflush(nullptr);
        ::_exit(code);
    }
    shutdown_and_exit(0);
}
