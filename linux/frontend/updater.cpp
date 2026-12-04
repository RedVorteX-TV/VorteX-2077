#include "frontend/updater.hpp"

#include <SDL2/SDL.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <regex>
#include <string>
#include <vector>

#include "core/logger.hpp"

#ifndef VX_VERSION
#define VX_VERSION "dev"
#endif

extern char** environ;

namespace cyport::lnx {
namespace {

constexpr const char* kTag = "VX_UPDATE";
constexpr const char* kApi = "https://api.github.com/repos/RedVorteX-TV/VorteX-2077/releases/latest";
constexpr const char* kReleases = "https://github.com/RedVorteX-TV/VorteX-2077/releases/latest";
constexpr const char* kAsset = "VorteX2077-aarch64.AppImage";

// Runs a program without a shell; its stdout is returned in `out` when given. The AppImage's LD_LIBRARY_PATH is
// left out so curl and sha256sum use the system's libraries.
int run(const std::vector<std::string>& argv, std::string* out) {
    int fds[2] = {-1, -1};
    if (out && ::pipe(fds) != 0) return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (out) {
        posix_spawn_file_actions_adddup2(&fa, fds[1], STDOUT_FILENO);
        posix_spawn_file_actions_addclose(&fa, fds[0]);
    }
    std::vector<std::string> env_store;
    for (char** e = environ; *e; ++e) {
        if (std::strncmp(*e, "LD_LIBRARY_PATH=", 16) == 0) continue;
        env_store.emplace_back(*e);
    }
    std::vector<char*> envp;
    for (auto& s : env_store) envp.push_back(s.data());
    envp.push_back(nullptr);
    std::vector<std::string> copy = argv;
    std::vector<char*> args;
    for (auto& a : copy) args.push_back(a.data());
    args.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, args[0], &fa, nullptr, args.data(), envp.data());
    posix_spawn_file_actions_destroy(&fa);
    if (out) ::close(fds[1]);
    if (rc != 0) {
        if (out) ::close(fds[0]);
        return -1;
    }
    if (out) {
        char buf[8192];
        ssize_t n;
        while ((n = ::read(fds[0], buf, sizeof(buf))) > 0) out->append(buf, static_cast<size_t>(n));
        ::close(fds[0]);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// "v0.1.266-vx5" / "0.1.266-vx5" -> {0, 1, 266, 5}
std::vector<long> version_numbers(const std::string& v) {
    std::vector<long> n;
    for (size_t i = 0; i < v.size();) {
        if (std::isdigit(static_cast<unsigned char>(v[i]))) {
            size_t j = i;
            while (j < v.size() && std::isdigit(static_cast<unsigned char>(v[j]))) ++j;
            n.push_back(std::strtol(v.substr(i, j - i).c_str(), nullptr, 10));
            i = j;
        } else {
            ++i;
        }
    }
    return n;
}

bool is_newer(const std::string& remote, const std::string& local) {
    const auto r = version_numbers(remote), l = version_numbers(local);
    if (r.size() < 4 || l.size() < 4) return false;  // a "dev" build or an odd tag: never offer
    return r > l;
}

struct Release {
    std::string tag, url, sha256;
};

bool latest_release(Release& rel) {
    std::string json;
    if (run({"curl", "-fsSL", "--max-time", "6", "-H", "Accept: application/vnd.github+json", "-H",
             "User-Agent: VorteX-2077", kApi},
            &json) != 0) {
        return false;
    }
    std::smatch m;
    if (!std::regex_search(json, m, std::regex("\"tag_name\"\\s*:\\s*\"([^\"]+)\""))) return false;
    rel.tag = m[1];
    // The asset object: "name": "<asset>", ... "digest": "sha256:...", ... "browser_download_url": "..."
    const size_t name = json.find(std::string("\"name\": \"") + kAsset + "\"");
    const size_t name2 = name == std::string::npos ? json.find(std::string("\"name\":\"") + kAsset + "\"") : name;
    if (name2 == std::string::npos) return false;
    const size_t url_key = json.find("\"browser_download_url\"", name2);
    if (url_key == std::string::npos) return false;
    const std::string tail = json.substr(url_key, 600);
    if (!std::regex_search(tail, m, std::regex("\"browser_download_url\"\\s*:\\s*\"([^\"]+)\""))) return false;
    rel.url = m[1];
    const std::string obj = json.substr(name2, url_key - name2);
    if (std::regex_search(obj, m, std::regex("\"digest\"\\s*:\\s*\"sha256:([0-9a-f]{64})\""))) rel.sha256 = m[1];
    return true;
}

bool looks_like_appimage(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    char h[11] = {};
    f.read(h, sizeof(h));
    if (f.gcount() < 11) return false;
    // ELF magic, and "AI" + type 2 at offset 8 (the AppImage magic).
    return std::memcmp(h, "\x7f" "ELF", 4) == 0 && h[8] == 'A' && h[9] == 'I' && h[10] == 2;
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

void tell(const std::string& text, bool error) {
    SDL_ShowSimpleMessageBox(error ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION, "VorteX 2077", text.c_str(),
                             nullptr);
}

}  // namespace

void check_for_update(int argc, char** argv) {
    Release rel;
    if (!latest_release(rel)) {
        CYP_LOGI(kTag, "Update check skipped (no connection, no curl or no release found)");
        return;
    }
    if (!is_newer(rel.tag, VX_VERSION)) {
        CYP_LOGI(kTag, "Up to date (%s, latest %s)", VX_VERSION, rel.tag.c_str());
        return;
    }
    const char* appimage = std::getenv("APPIMAGE");
    if (!appimage || !*appimage) {
        tell("Hay una versión nueva de VorteX 2077: " + rel.tag + " (tienes " VX_VERSION ").\n\nDescárgala en:\n" +
                 kReleases,
             false);
        return;
    }
    if (ask("Hay una versión nueva de VorteX 2077: " + rel.tag + "\n(tienes " VX_VERSION ")\n\n"
            "¿Actualizar ahora? Se descarga y se abre sola.\n\n"
            "A new version is available. Update now?",
            "Actualizar / Update", "Ahora no / Not now") != 1) {
        return;
    }

    const std::string target = appimage;
    const std::string tmp = target + ".download";
    ::unlink(tmp.c_str());
    CYP_LOGI(kTag, "Downloading %s -> %s", rel.url.c_str(), tmp.c_str());
    const int rc = run({"curl", "-fL", "--retry", "2", "--max-time", "600", "-o", tmp, "-H", "User-Agent: VorteX-2077",
                        rel.url},
                       nullptr);
    struct stat st{};
    if (rc != 0 || ::stat(tmp.c_str(), &st) != 0 || st.st_size < (1 << 20) || !looks_like_appimage(tmp)) {
        ::unlink(tmp.c_str());
        tell("No se ha podido descargar la actualización. Sigue la versión actual.\n\nPuedes descargarla en:\n" +
                 std::string(kReleases),
             true);
        return;
    }
    if (!rel.sha256.empty()) {
        std::string out;
        if (run({"sha256sum", tmp}, &out) == 0 && out.compare(0, 64, rel.sha256) != 0) {
            ::unlink(tmp.c_str());
            tell("La descarga no coincide con la de GitHub (SHA-256). No se ha cambiado nada.", true);
            return;
        }
    }
    ::chmod(tmp.c_str(), 0755);
    // Same folder, same name: one rename replaces the old file (the running copy stays mounted until it exits).
    if (::rename(tmp.c_str(), target.c_str()) != 0) {
        const int err = errno;
        ::unlink(tmp.c_str());
        tell(std::string("No se ha podido reemplazar la AppImage (") + std::strerror(err) +
                 ").\n\nDescárgala en:\n" + kReleases,
             true);
        return;
    }
    CYP_LOGI(kTag, "Updated to %s: restarting", rel.tag.c_str());
    tell("VorteX 2077 actualizado a " + rel.tag + ".\nSe abre ahora la versión nueva.", false);
    SDL_Quit();
    std::vector<char*> args;
    args.push_back(const_cast<char*>(target.c_str()));
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    ::unsetenv("LD_LIBRARY_PATH");
    ::execv(target.c_str(), args.data());
    // execv only returns on failure: the new file is in place, the next start uses it.
    std::fprintf(stderr, "VorteX 2077: restart failed (%s); the update is installed, open it again.\n",
                 std::strerror(errno));
    std::exit(0);
}

}  // namespace cyport::lnx
