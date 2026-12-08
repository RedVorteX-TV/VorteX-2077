#include "frontend/config.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

namespace cyport::lnx {
namespace {

std::string home() {
    const char* h = std::getenv("HOME");
    return (h && *h) ? h : "/tmp";
}

std::string env_or(const char* name, const std::string& fallback) {
    const char* v = std::getenv(name);
    return (v && *v) ? v : fallback;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string expand(const std::string& v) {
    if (!v.empty() && v[0] == '~') return home() + v.substr(1);
    return v;
}

bool parse_bool(const std::string& v) {
    return v == "1" || v == "true" || v == "yes" || v == "on";
}

uint32_t parse_u32(const std::string& v, uint32_t fallback) {
    char* end = nullptr;
    errno = 0;
    const unsigned long n = std::strtoul(v.c_str(), &end, 10);
    if (errno || end == v.c_str()) return fallback;
    return static_cast<uint32_t>(n);
}

bool parse_resolution(const std::string& v, uint32_t& w, uint32_t& h) {
    if (v.empty() || v == "auto" || v == "0") {
        w = h = 0;
        return true;
    }
    unsigned a = 0, b = 0;
    if (std::sscanf(v.c_str(), "%ux%u", &a, &b) != 2 || a < 320 || b < 240) return false;
    w = a;
    h = b;
    return true;
}

bool set_key(Settings& s, const std::string& key, const std::string& val) {
    if (key == "game_dir") s.game_root = expand(val);
    else if (key == "data_dir") s.data_dir = expand(val);
    else if (key == "log_dir") s.log_dir = expand(val);
    else if (key == "resolution") return parse_resolution(val, s.game_width, s.game_height);
    // Present-time upscaler, removed in CyPort 0.1.271: old settings files are read without complaint.
    else if (key == "upscaler" || key == "fsr_sharpness" || key == "sgsr_sharpness") return true;
    else if (key == "unlock_refresh") s.unlock_refresh = parse_bool(val);
    else if (key == "fps_limit") s.fps_limit = parse_u32(val, 0);
    else if (key == "low_latency") s.low_latency = parse_bool(val);
    else if (key == "game_frame_gen_engine") s.game_fg_engine = parse_u32(val, 0);
    else if (key == "metalfx_upscaler") s.mtlfx_upscaler = (val == "sgsr2" || val == "1") ? 1 : 0;
    else if (key == "ram_mb") s.ram_mb = parse_u32(val, 0);
    else if (key == "soc_name") s.soc_name = val;
    else if (key == "windowed") s.windowed = parse_bool(val);
    else if (key == "shader_warmup") s.pso_warmup = parse_bool(val);
    else if (key == "perf_diagnostics") s.perf_diagnostics = parse_bool(val);
    else if (key == "tu_debug") s.tu_debug = val;
    else if (key == "tu_autotune") s.tu_autotune = val;
    else if (key == "lsfg_dll") s.lsfg_dll = expand(val);
    else if (key == "frame_gen") {
        const uint32_t n = parse_u32(val, 0);
        s.frame_gen = (n == 2 || n == 3) ? n : 0;
    } else if (key == "frame_gen_flow") s.fg_flow = std::min<uint32_t>(100, std::max<uint32_t>(25, parse_u32(val, 50)));
    else if (key == "frame_gen_performance") s.fg_performance = parse_bool(val);
    else if (key == "debug_log") s.debug_log = parse_bool(val);
    else if (key == "gpu_breadcrumbs") s.gpu_breadcrumbs = parse_bool(val);
    else if (key == "check_updates") s.check_updates = parse_bool(val);
    else if (key == "big_cores") s.big_cores = parse_bool(val);
    else return false;
    return true;
}

void finish_defaults(Settings& s) {
    const std::string data_home = env_or("XDG_DATA_HOME", home() + "/.local/share");
    if (s.game_root.empty()) s.game_root = home() + "/Games/Cyberpunk2077";
    if (s.data_dir.empty()) s.data_dir = data_home + "/vortex-2077";
    if (s.log_dir.empty()) s.log_dir = s.data_dir + "/logs";
    while (s.game_root.size() > 1 && s.game_root.back() == '/') s.game_root.pop_back();
}

}  // namespace

std::string default_config_path() {
    return env_or("XDG_CONFIG_HOME", home() + "/.config") + "/vortex-2077/config.ini";
}

void load_config(const std::string& path, Settings& s) {
    std::ifstream in(path);
    std::string line;
    int n = 0;
    while (in && std::getline(in, line)) {
        ++n;
        const std::string t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';' || t[0] == '[') continue;
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(t.substr(0, eq)), val = trim(t.substr(eq + 1));
        if (!set_key(s, key, val)) std::fprintf(stderr, "%s:%d: ignored '%s'\n", path.c_str(), n, t.c_str());
    }
    finish_defaults(s);
}

bool apply_args(int argc, char** argv, Settings& s, std::string& error) {
    auto need = [&](int& i, const char* opt) -> const char* {
        if (i + 1 >= argc) {
            error = std::string(opt) + " needs a value";
            return nullptr;
        }
        return argv[++i];
    };
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const char* v = nullptr;
        if (a == "--config") {
            ++i;
        } else if (a == "--game") {
            if (!(v = need(i, "--game"))) return false;
            s.game_root = expand(v);
        } else if (a == "--data") {
            if (!(v = need(i, "--data"))) return false;
            s.data_dir = expand(v);
            s.log_dir = s.data_dir + "/logs";
        } else if (a == "--resolution") {
            if (!(v = need(i, "--resolution"))) return false;
            if (!parse_resolution(v, s.game_width, s.game_height)) {
                error = "bad --resolution (use WIDTHxHEIGHT, e.g. 1280x720)";
                return false;
            }
        } else if (a == "--fps-limit") {
            if (!(v = need(i, "--fps-limit"))) return false;
            s.fps_limit = parse_u32(v, 0);
        } else if (a == "--frame-gen") {
            if (!(v = need(i, "--frame-gen"))) return false;
            set_key(s, "frame_gen", v);
        } else if (a == "--lsfg-dll") {
            if (!(v = need(i, "--lsfg-dll"))) return false;
            s.lsfg_dll = expand(v);
        } else if (a == "--ram-mb") {
            if (!(v = need(i, "--ram-mb"))) return false;
            s.ram_mb = parse_u32(v, 0);
        } else if (a == "--windowed") {
            s.windowed = true;
        } else if (a == "--compile-shaders") {
            s.compile_shaders_only = true;
        } else if (a == "--debug-log") {
            s.debug_log = true;
        } else if (a == "--no-update-check") {
            s.check_updates = false;
        } else if (a == "--big-cores") {
            s.big_cores = true;
        } else if (a == "--no-big-cores") {
            s.big_cores = false;
        } else if (a == "--perf-diagnostics") {
            s.perf_diagnostics = true;
        } else {
            error = "unknown option " + a;
            return false;
        }
    }
    finish_defaults(s);
    return true;
}

void write_config_if_missing(const std::string& path, const Settings& s) {
    struct stat st{};
    if (::stat(path.c_str(), &st) == 0) return;
    const size_t slash = path.rfind('/');
    if (slash != std::string::npos) {
        std::string dir;
        for (size_t i = 0; i < slash; ++i) {
            dir.push_back(path[i]);
            if (path[i + 1] == '/' || i + 1 == slash) ::mkdir(dir.c_str(), 0755);
        }
    }
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return;
    std::fprintf(f,
                 "# VorteX 2077 settings (Cyberpunk 2077 macOS build on ArmadaOS)\n"
                 "# Folder that holds Cyberpunk2077.app\n"
                 "game_dir = %s\n"
                 "data_dir = %s\n"
                 "# Resolution the game renders at in Steam's game mode: auto = the display's. A smaller one (e.g.\n"
                 "# 1280x720) is scaled to the screen by gamescope (Steam's scaling filter: FSR, NIS...).\n"
                 "resolution = %s\n"
                 "# 0 = no limit\n"
                 "fps_limit = %u\n"
                 "low_latency = %s\n"
                 "# Do not wait for the display's refresh (more FPS than Hz, may tear)\n"
                 "unlock_refresh = %s\n"
                 "# Memory the game is told the machine has, in MiB (0 = real). Lower it if the game is killed.\n"
                 "ram_mb = %u\n"
                 "# Build missing shaders before the game starts (longer start, fewer stutters)\n"
                 "shader_warmup = %s\n"
                 "# LSFG frame generation: your own Lossless.dll, frame_gen = 0 | 2 | 3\n"
                 "lsfg_dll = %s\n"
                 "frame_gen = %u\n"
                 "frame_gen_flow = %u\n"
                 "frame_gen_performance = %s\n"
                 "# Mesa Turnip flags (advanced)\n"
                 "tu_debug = %s\n"
                 "tu_autotune = %s\n"
                 "windowed = %s\n"
                 "debug_log = %s\n"
                 "# Per-draw GPU markers to find the draw behind a GPU crash (DEVICE_LOST). Much slower: debugging only\n"
                 "gpu_breadcrumbs = %s\n"
                 "# Look for a new version on GitHub when starting (and offer to update)\n"
                 "check_updates = %s\n"
                 "# Experiment: the game's main threads only on the big CPU cores (may help or hurt in crowds)\n"
                 "big_cores = %s\n",
                 s.game_root.c_str(), s.data_dir.c_str(),
                 s.game_width ? (std::to_string(s.game_width) + "x" + std::to_string(s.game_height)).c_str() : "auto",
                 s.fps_limit, s.low_latency ? "true" : "false", s.unlock_refresh ? "true" : "false", s.ram_mb, s.pso_warmup ? "true" : "false", s.lsfg_dll.c_str(),
                 s.frame_gen, s.fg_flow, s.fg_performance ? "true" : "false", s.tu_debug.c_str(),
                 s.tu_autotune.c_str(), s.windowed ? "true" : "false", s.debug_log ? "true" : "false",
                 s.gpu_breadcrumbs ? "true" : "false",
                 s.check_updates ? "true" : "false", s.big_cores ? "true" : "false");
    std::fclose(f);
}

}  // namespace cyport::lnx
