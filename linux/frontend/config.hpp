// Settings of the Linux frontend: ~/.config/vortex-2077/config.ini (key = value), overridden by the command line.
#pragma once

#include <cstdint>
#include <string>

namespace cyport::lnx {

struct Settings {
    std::string game_root;      // folder with Cyberpunk2077.app
    std::string data_dir;       // shader cache, runtime data
    std::string log_dir;
    uint32_t game_width = 0;    // screen size the game sees; 0 = the display's
    uint32_t game_height = 0;
    uint32_t fps_limit = 0;
    bool low_latency = false;
    bool unlock_refresh = false;   // MAILBOX presents: no wait for the display's refresh (CyPort 0.1.271+)
    uint32_t game_fg_engine = 0;   // game's own frame generation: 0 auto, 1 camera, 2 motion vectors, 3 LSFG
    uint32_t mtlfx_upscaler = 0;   // MetalFX temporal: 0 runtime's own, 1 SGSR 2
    uint32_t ram_mb = 0;
    std::string soc_name = "Snapdragon 8 Elite";
    bool windowed = false;
    bool compile_shaders_only = false;
    bool pso_warmup = true;
    bool perf_diagnostics = false;
    std::string tu_debug;
    std::string tu_autotune;
    std::string lsfg_dll;
    uint32_t frame_gen = 0;
    uint32_t fg_flow = 50;
    bool fg_performance = true;
    bool debug_log = false;
    bool gpu_breadcrumbs = false;  // forensic per-draw GPU markers (DEVICE_LOST hunting; slow)
    bool check_updates = true;  // look for a newer release on GitHub at start
    bool big_cores = false;     // experiment: GameThread and redDispatcher threads bound to the big cores
};

std::string default_config_path();
// Fills defaults, then the values of `path` (missing file = defaults only).
void load_config(const std::string& path, Settings& s);
// Command line over the file. False with `error` set on an unknown or malformed option.
bool apply_args(int argc, char** argv, Settings& s, std::string& error);
// Writes a commented settings file with the current values the first time, so it can be edited later.
void write_config_if_missing(const std::string& path, const Settings& s);

}  // namespace cyport::lnx
