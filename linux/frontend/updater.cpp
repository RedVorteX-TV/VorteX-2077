#include "frontend/updater.hpp"

#include <SDL2/SDL.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cctype>
#include <cstdarg>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <regex>
#include <set>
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
constexpr const char* kUpdatedFromEnv = "VORTEX_UPDATED_FROM";

std::set<int> g_startup_fds;
sigset_t g_startup_mask;
bool g_startup_noted = false;
std::string g_update_log;

// <log dir>/update.log: one line per step, kept across runs (the game's own log starts later, and the restart
// replaces this process).
void ulog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void ulog(const char* fmt, ...) {
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[VX_UPDATE] %s\n", msg);
    if (g_update_log.empty()) return;
    if (FILE* f = std::fopen(g_update_log.c_str(), "a")) {
        char when[32];
        const std::time_t t = std::time(nullptr);
        std::tm tm{};
        localtime_r(&t, &tm);
        std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &tm);
        std::fprintf(f, "%s [%d] %s\n", when, static_cast<int>(::getpid()), msg);
        std::fclose(f);
    }
}

std::vector<int> open_fds() {
    std::vector<int> fds;
    if (DIR* d = ::opendir("/proc/self/fd")) {
        const int self = ::dirfd(d);
        while (dirent* e = ::readdir(d)) {
            if (!std::isdigit(static_cast<unsigned char>(e->d_name[0]))) continue;
            const int fd = std::atoi(e->d_name);
            if (fd != self) fds.push_back(fd);
        }
        ::closedir(d);
    }
    return fds;
}

// Before the restart: what this process opened (SDL, curl pipes, sockets) is closed by execv; what it was started
// with (stdio, the AppImage runtime's mount descriptor and keep-alive pipe, anything Steam passes) stays.
void prepare_exec_state() {
    int marked = 0;
    for (const int fd : open_fds()) {
        if (fd <= 2 || g_startup_fds.count(fd)) continue;
        const int flags = ::fcntl(fd, F_GETFD);
        if (flags >= 0 && !(flags & FD_CLOEXEC) && ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == 0) ++marked;
    }
    if (g_startup_noted) ::pthread_sigmask(SIG_SETMASK, &g_startup_mask, nullptr);
    ulog("restart: %d descriptor(s) opened by this run set to close on exec; signal mask restored", marked);
}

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
    if (SDL_ShowMessageBox(&data, &id) != 0) {
        ulog("message box failed: %s", SDL_GetError());
        return 0;
    }
    return id;
}

void tell(const std::string& text, bool error) {
    if (SDL_ShowSimpleMessageBox(error ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION, "VorteX 2077",
                                 text.c_str(), nullptr) != 0) {
        ulog("message box failed: %s", SDL_GetError());
    }
}

}  // namespace

void note_startup_state() {
    for (const int fd : open_fds()) g_startup_fds.insert(fd);
    g_startup_noted = ::pthread_sigmask(SIG_SETMASK, nullptr, &g_startup_mask) == 0;
}

void check_for_update(int argc, char** argv, const std::string& log_dir) {
    g_update_log = log_dir.empty() ? std::string() : log_dir + "/update.log";
    if (const char* from = std::getenv(kUpdatedFromEnv)) {
        // This process is the restart after an update: no second check (GitHub's API can lag a few seconds).
        ulog("started %s after the update from %s (APPIMAGE=%s)", VX_VERSION, from,
             std::getenv("APPIMAGE") ? std::getenv("APPIMAGE") : "-");
        ::unsetenv(kUpdatedFromEnv);
        return;
    }
    Release rel;
    if (!latest_release(rel)) {
        CYP_LOGI(kTag, "Update check skipped (no connection, no curl or no release found)");
        return;
    }
    if (!is_newer(rel.tag, VX_VERSION)) {
        ulog("up to date (%s, latest %s)", VX_VERSION, rel.tag.c_str());
        return;
    }
    ulog("%s has %s; asking", VX_VERSION, rel.tag.c_str());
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
        ulog("not now");
        return;
    }

    // The real file (a Steam shortcut or a symlink may point at it): the new one goes in the same folder.
    char* real = ::realpath(appimage, nullptr);
    const std::string target = real ? real : appimage;
    std::free(real);
    const std::string tmp = target + ".download";
    ::unlink(tmp.c_str());
    ulog("downloading %s -> %s", rel.url.c_str(), tmp.c_str());
    const int rc = run({"curl", "-fsSL", "--retry", "2", "--max-time", "600", "-o", tmp, "-H",
                        "User-Agent: VorteX-2077", rel.url},
                       nullptr);
    struct stat st{};
    if (rc != 0 || ::stat(tmp.c_str(), &st) != 0 || st.st_size < (1 << 20) || !looks_like_appimage(tmp)) {
        ulog("download failed (curl %d, %lld bytes)", rc, static_cast<long long>(st.st_size));
        ::unlink(tmp.c_str());
        tell("No se ha podido descargar la actualización. Sigue la versión actual.\n\nPuedes descargarla en:\n" +
                 std::string(kReleases),
             true);
        return;
    }
    if (!rel.sha256.empty()) {
        std::string out;
        if (run({"sha256sum", tmp}, &out) == 0 && out.compare(0, 64, rel.sha256) != 0) {
            ulog("SHA-256 mismatch");
            ::unlink(tmp.c_str());
            tell("La descarga no coincide con la de GitHub (SHA-256). No se ha cambiado nada.", true);
            return;
        }
    }
    ::chmod(tmp.c_str(), 0755);
    // Same folder, same name: one rename replaces the old file (the running copy stays mounted until it exits).
    if (::rename(tmp.c_str(), target.c_str()) != 0) {
        const int err = errno;
        ulog("rename failed: %s", std::strerror(err));
        ::unlink(tmp.c_str());
        tell(std::string("No se ha podido reemplazar la AppImage (") + std::strerror(err) +
                 ").\n\nDescárgala en:\n" + kReleases,
             true);
        return;
    }
    ulog("installed %s (%lld bytes) as %s", rel.tag.c_str(), static_cast<long long>(st.st_size), target.c_str());
    tell("VorteX 2077 actualizado a " + rel.tag + ".\nSe abre ahora la versión nueva.", false);
    SDL_Quit();
    std::vector<char*> args;
    args.push_back(const_cast<char*>(target.c_str()));
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    // The AppImage's own variables are set again by the new runtime; LD_LIBRARY_PATH by its AppRun.
    ::unsetenv("LD_LIBRARY_PATH");
    ::setenv(kUpdatedFromEnv, VX_VERSION, 1);
    prepare_exec_state();
    ulog("restart: execv %s", target.c_str());
    ::execv(target.c_str(), args.data());
    // execv only returns on failure: the new file is in place, the next start uses it.
    const int err = errno;
    ulog("restart failed: %s", std::strerror(err));
    tell(std::string("VorteX 2077 se ha actualizado a ") + rel.tag +
             ", pero no se ha podido abrir solo (" + std::strerror(err) + ").\n\nÁbrelo otra vez.",
         false);
    std::exit(0);
}

}  // namespace cyport::lnx
