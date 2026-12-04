#include "frontend/game_picker.hpp"

#include <SDL2/SDL.h>
#include <dirent.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

extern char** environ;

namespace cyport::lnx {
namespace {

bool is_dir(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool has_game(const std::string& root) {
    struct stat st{};
    return ::stat((root + "/Cyberpunk2077.app/Contents/MacOS/Cyberpunk2077").c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string strip_slash(std::string p) {
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    return p;
}

std::vector<std::string> subdirs(const std::string& dir) {
    std::vector<std::string> out;
    DIR* d = ::opendir(dir.c_str());
    if (!d) return out;
    while (dirent* e = ::readdir(d)) {
        const std::string n = e->d_name;
        if (n == "." || n == ".." || n[0] == '.') continue;
        const std::string p = dir + "/" + n;
        if (is_dir(p)) out.push_back(p);
    }
    ::closedir(d);
    return out;
}

// Runs a dialog program and returns what it printed (first line), "" when cancelled or not installed.
std::string run_dialog(const std::vector<std::string>& argv) {
    int fds[2];
    if (::pipe(fds) != 0) return "";
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&fa, fds[0]);
    // The AppImage may point LD_LIBRARY_PATH at its bundled SDL: the desktop's dialog program needs its own libraries.
    std::vector<std::string> env_store;
    for (char** e = environ; *e; ++e) {
        if (std::string(*e).rfind("LD_LIBRARY_PATH=", 0) == 0) continue;
        env_store.emplace_back(*e);
    }
    std::vector<char*> envp;
    for (auto& s : env_store) envp.push_back(s.data());
    envp.push_back(nullptr);
    std::vector<char*> args;
    std::vector<std::string> copy = argv;
    for (auto& a : copy) args.push_back(a.data());
    args.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, args[0], &fa, nullptr, args.data(), envp.data());
    posix_spawn_file_actions_destroy(&fa);
    ::close(fds[1]);
    if (rc != 0) {
        ::close(fds[0]);
        return "";
    }
    std::string out;
    char buf[4096];
    ssize_t n;
    while ((n = ::read(fds[0], buf, sizeof(buf))) > 0) out.append(buf, static_cast<size_t>(n));
    ::close(fds[0]);
    int status = 0;
    ::waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) return "";
    const size_t nl = out.find('\n');
    if (nl != std::string::npos) out.resize(nl);
    return out;
}

bool tool_exists(const char* name) {
    const char* path = std::getenv("PATH");
    std::stringstream ss(path ? path : "/usr/bin:/bin");
    std::string dir;
    while (std::getline(ss, dir, ':')) {
        if (!dir.empty() && ::access((dir + "/" + name).c_str(), X_OK) == 0) return true;
    }
    return false;
}

std::string pick_folder(const std::string& start) {
    const std::string title = "VorteX 2077 - Carpeta del juego (la que contiene Cyberpunk2077.app)";
    if (tool_exists("kdialog")) {
        return run_dialog({"kdialog", "--title", title, "--getexistingdirectory", start});
    }
    if (tool_exists("zenity")) {
        return run_dialog({"zenity", "--file-selection", "--directory", "--title=" + title, "--filename=" + start + "/"});
    }
    if (tool_exists("yad")) {
        return run_dialog({"yad", "--file", "--directory", "--title=" + title, "--filename=" + start + "/"});
    }
    return "\x01";  // no dialog program
}

int ask(const std::string& text, const char* yes, const char* no) {
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, yes},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, no},
    };
    SDL_MessageBoxData data{};
    data.flags = SDL_MESSAGEBOX_INFORMATION;
    data.title = "VorteX 2077";
    data.message = text.c_str();
    data.numbuttons = 2;
    data.buttons = buttons;
    int id = 0;
    if (SDL_ShowMessageBox(&data, &id) != 0) return 0;
    return id;
}

}  // namespace

std::string resolve_game_root(const std::string& picked) {
    if (picked.empty()) return "";
    const std::string p = strip_slash(picked);
    if (has_game(p)) return p;
    // The .app itself, or a folder inside it.
    const size_t app = p.find("/Cyberpunk2077.app");
    if (app != std::string::npos && has_game(p.substr(0, app))) return p.substr(0, app);
    // The folder that holds the game folder (e.g. the SD card's root).
    for (const auto& d : subdirs(p)) {
        if (has_game(d)) return d;
    }
    return "";
}

std::string find_game_root_automatically() {
    const char* home = std::getenv("HOME");
    const char* user = std::getenv("USER");
    std::vector<std::string> roots;
    // Next to the AppImage (or inside the game folder with it): $APPIMAGE is the AppImage's own path.
    if (const char* ai = std::getenv("APPIMAGE")) {
        std::string dir = ai;
        const size_t sl = dir.rfind('/');
        if (sl != std::string::npos && sl > 0) {
            dir.resize(sl);
            roots.push_back(dir);
            const size_t up = dir.rfind('/');
            if (up != std::string::npos && up > 0) roots.push_back(dir.substr(0, up));
        }
    }
    if (home) {
        roots.push_back(home);
        roots.push_back(std::string(home) + "/Games");
    }
    // Removable drives and SD cards (KDE / udisks mount them here), and two levels below each.
    for (const std::string base : {std::string("/run/media/") + (user ? user : ""), std::string("/media/") + (user ? user : ""),
                                   std::string("/mnt")}) {
        for (const auto& drive : subdirs(base)) {
            roots.push_back(drive);
            for (const auto& sub : subdirs(drive)) roots.push_back(sub);
        }
    }
    for (const auto& r : roots) {
        if (has_game(r)) return r;
        for (const auto& d : subdirs(r)) {
            if (has_game(d)) return d;
        }
    }
    return "";
}

std::string ask_for_game_root(const std::string& looked_at) {
    const char* home = std::getenv("HOME");
    std::string start = home ? home : "/";
    std::string note = "No se encuentra Cyberpunk 2077 en:\n" + looked_at +
                       "\n\nElige la carpeta del juego: la que contiene Cyberpunk2077.app.\n"
                       "(Game not found: choose the folder that holds Cyberpunk2077.app.)";
    for (;;) {
        if (ask(note, "Elegir carpeta / Choose", "Salir / Quit") != 1) return "";
        const std::string picked = pick_folder(start);
        if (picked == "\x01") {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "VorteX 2077",
                                     "No hay un selector de carpetas (kdialog o zenity) en este sistema.\n"
                                     "Escribe la ruta en game_dir de ~/.config/vortex-2077/config.ini",
                                     nullptr);
            return "";
        }
        if (picked.empty()) continue;  // cancelled the file dialog: back to the question
        const std::string root = resolve_game_root(picked);
        if (!root.empty()) return root;
        start = picked;
        note = "En esa carpeta no está el juego:\n" + picked +
               "\n\nTiene que ser la carpeta que contiene Cyberpunk2077.app\n"
               "(la que creó el extractor, normalmente Cyberpunk2077).";
    }
}

bool save_game_dir(const std::string& cfg_path, const std::string& dir) {
    std::ifstream in(cfg_path);
    std::stringstream body;
    std::string line;
    bool replaced = false;
    while (in && std::getline(in, line)) {
        size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (!replaced && line.compare(i, 8, "game_dir") == 0 &&
            line.find('=', i) != std::string::npos) {
            body << "game_dir = " << dir << "\n";
            replaced = true;
        } else {
            body << line << "\n";
        }
    }
    in.close();
    if (!replaced) body << "game_dir = " << dir << "\n";
    std::ofstream out(cfg_path, std::ios::trunc);
    out << body.str();
    return static_cast<bool>(out);
}

}  // namespace cyport::lnx
