#include "platform/platform.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dirent.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace shrike::platform {
    namespace {

        std::filesystem::path GetHomeDir() {
            if (const char *home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
                return std::filesystem::path(home);
            }
            return std::filesystem::current_path();
        }

        std::filesystem::path GetDataHome() {
            if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg != nullptr && xdg[0] != '\0') {
                return std::filesystem::path(xdg);
            }
            return GetHomeDir() / ".local" / "share";
        }

        std::filesystem::path GetExecutableDir() {
            char buffer[4096];
            const ssize_t len = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
            if (len > 0) {
                buffer[len] = '\0';
                return std::filesystem::path(buffer).parent_path();
            }
            return std::filesystem::current_path();
        }

        Display *GetXDisplay() {
            static Display *display = XOpenDisplay(nullptr);
            return display;
        }

        int g_last_x_error = 0;

        int HandleXError(Display * /*display*/, XErrorEvent *event) {
            g_last_x_error = event != nullptr && event->error_code != 0 ? event->error_code : 1;
            return 0;
        }

        // Installs a temporary non-fatal X11 error handler. CEF Chrome-style
        // windows can hand us a handle before the native X window is ready (or a
        // stale child handle), and the default Xlib error handler would abort the
        // whole process on BadWindow.
        class XErrorTrap {
        public:
            explicit XErrorTrap(Display *display) : display_(display) {
                g_last_x_error = 0;
                previous_ = XSetErrorHandler(&HandleXError);
            }

            ~XErrorTrap() {
                if (display_ != nullptr) XSync(display_, False);
                XSetErrorHandler(previous_);
            }

            XErrorTrap(const XErrorTrap &) = delete;
            XErrorTrap &operator=(const XErrorTrap &) = delete;

            bool Sync() {
                if (display_ == nullptr) return false;
                XSync(display_, False);
                return g_last_x_error == 0;
            }

        private:
            Display *display_;
            XErrorHandler previous_;
        };

        bool IsValidXWindow(Display *display, Window window) {
            if (display == nullptr || window == 0) return false;
            XErrorTrap trap(display);
            XWindowAttributes attributes{};
            const Status status = XGetWindowAttributes(display, window, &attributes);
            return trap.Sync() && status != 0;
        }

        // Reads the parent pid of a process from /proc/<pid>/stat.
        bool ReadParentPid(pid_t pid, pid_t &ppid) {
            std::ifstream in("/proc/" + std::to_string(pid) + "/stat");
            if (!in) return false;
            std::string line;
            std::getline(in, line);
            // Format: pid (comm) state ppid ... where comm may contain spaces/parens.
            const size_t rparen = line.rfind(')');
            if (rparen == std::string::npos) return false;
            std::istringstream rest(line.substr(rparen + 1));
            char state = 0;
            int parent = 0;
            if (!(rest >> state >> parent)) return false;
            ppid = static_cast<pid_t>(parent);
            return true;
        }

        uint64_t ReadRssBytes(pid_t pid) {
            std::ifstream in("/proc/" + std::to_string(pid) + "/status");
            if (!in) return 0;
            std::string key;
            while (in >> key) {
                if (key == "VmRSS:") {
                    uint64_t kb = 0;
                    std::string unit;
                    in >> kb >> unit;
                    return kb * 1024ULL;
                }
                std::string line;
                std::getline(in, line);
            }
            return 0;
        }

    } // namespace

    std::string UserDataDir() {
        const std::filesystem::path dir = GetDataHome() / "ShrikeBrowser" / "UserData";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return dir.string();
    }

    std::string HistoryFilePath() {
        const std::filesystem::path dir = GetDataHome() / "ShrikeBrowser";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return (dir / "history.tsv").string();
    }

    std::string AdGuardFiltersDir() {
        const std::filesystem::path exe_dir = GetExecutableDir();
        const std::filesystem::path cwd = std::filesystem::current_path();
        const std::vector<std::filesystem::path> candidates = {
                exe_dir / "resources" / "adguard" / "filters",
                exe_dir / ".." / "resources" / "adguard" / "filters",
                exe_dir / ".." / "share" / "shrike" / "resources" / "adguard" / "filters",
                cwd / "resources" / "adguard" / "filters",
                "/usr/share/shrike/resources/adguard/filters",
        };
        for (const auto &candidate: candidates) {
            std::error_code ec;
            if (std::filesystem::is_directory(candidate, ec)) {
                return std::filesystem::weakly_canonical(candidate, ec).string();
            }
        }
        return {};
    }

    std::string NewTabPagePath() {
        const std::filesystem::path exe_dir = GetExecutableDir();
        const std::filesystem::path cwd = std::filesystem::current_path();
        const std::vector<std::filesystem::path> candidates = {
                exe_dir / "resources" / "newtab.html",
                exe_dir / ".." / "resources" / "newtab.html",
                exe_dir / ".." / "share" / "shrike" / "resources" / "newtab.html",
                cwd / "resources" / "newtab.html",
                "/usr/share/shrike/resources/newtab.html",
        };
        for (const auto &candidate: candidates) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(candidate, ec)) {
                return std::filesystem::weakly_canonical(candidate, ec).string();
            }
        }
        return {};
    }

    std::string NewTabPageUrl() {
        const std::string path = NewTabPagePath();
        if (path.empty()) return {};
        std::string url = "file:///";
        for (size_t i = 0; i < path.size(); ++i) {
            char c = path[i];
            if (i == 0 && c == '/') continue;
            const unsigned char uc = static_cast<unsigned char>(c);
            const bool safe = (uc >= 'A' && uc <= 'Z') || (uc >= 'a' && uc <= 'z') || (uc >= '0' && uc <= '9') ||
                              c == '-' || c == '_' || c == '.' || c == '~' || c == '/' || c == ':';
            if (safe) {
                url.push_back(c);
            } else {
                static const char hex[] = "0123456789ABCDEF";
                url.push_back('%');
                url.push_back(hex[(uc >> 4) & 0xF]);
                url.push_back(hex[uc & 0xF]);
            }
        }
        return url;
    }

    std::string AdblockAllowlistPath() {
        const std::filesystem::path dir = GetDataHome() / "ShrikeBrowser";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return (dir / "adblock_allowlist.txt").string();
    }

    std::string AdblockStatsPath() {
        const std::filesystem::path dir = GetDataHome() / "ShrikeBrowser";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return (dir / "adblock_stats.tsv").string();
    }

    void ConfigureProcess() {
        // No global process configuration needed on Linux.
    }

    uint64_t NowMs() {
        using namespace std::chrono;
        return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }

    std::string ProcessTreeMemoryLabel() {
        const pid_t root_pid = getpid();

        // Collect all processes and their parents.
        std::unordered_map<pid_t, pid_t> parent_of;
        DIR *dir = opendir("/proc");
        if (dir != nullptr) {
            while (dirent *entry = readdir(dir)) {
                const char *name = entry->d_name;
                if (name[0] < '0' || name[0] > '9') continue;
                const pid_t pid = static_cast<pid_t>(std::atoi(name));
                pid_t ppid = 0;
                if (pid > 0 && ReadParentPid(pid, ppid)) {
                    parent_of[pid] = ppid;
                }
            }
            closedir(dir);
        }

        // Walk the process tree rooted at this process.
        std::unordered_set<pid_t> tree{root_pid};
        bool added = true;
        while (added) {
            added = false;
            for (const auto &[pid, ppid]: parent_of) {
                if (tree.count(ppid) && !tree.count(pid)) {
                    tree.insert(pid);
                    added = true;
                }
            }
        }

        uint64_t total_bytes = 0;
        for (pid_t pid: tree) {
            total_bytes += ReadRssBytes(pid);
        }

        const double mb = static_cast<double>(total_bytes) / (1024.0 * 1024.0);
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.1f MB - %zu proc", mb, tree.size());
        return buf;
    }

    void ShowChildWindow(NativeHandle child, bool show) {
        if (!child) return;
        Display *display = GetXDisplay();
        if (display == nullptr) return;
        const Window xwindow = static_cast<Window>(child);
        if (!IsValidXWindow(display, xwindow)) return;
        XErrorTrap trap(display);
        if (show) {
            XMapWindow(display, xwindow);
        } else {
            XUnmapWindow(display, xwindow);
        }
        XFlush(display);
        trap.Sync();
    }

    void MoveChildWindow(NativeHandle child, int x, int y, int width, int height) {
        if (!child) return;
        Display *display = GetXDisplay();
        if (display == nullptr) return;
        const Window xwindow = static_cast<Window>(child);
        if (!IsValidXWindow(display, xwindow)) return;
        XErrorTrap trap(display);
        XMoveResizeWindow(display, xwindow, x, y, static_cast<unsigned int>(std::max(1, width)),
                          static_cast<unsigned int>(std::max(1, height)));
        XFlush(display);
        trap.Sync();
    }

    bool ApplyWindowBranding(NativeHandle window) {
        if (!window) return false;
        Display *display = GetXDisplay();
        if (display == nullptr) return false;

        const Window xwindow = static_cast<Window>(window);
        if (!IsValidXWindow(display, xwindow)) return false;
        const std::filesystem::path exe_dir = GetExecutableDir();
        const std::filesystem::path cwd = std::filesystem::current_path();
        const std::vector<std::filesystem::path> candidates = {
                exe_dir / "resources" / "shrike.png",
                exe_dir / ".." / "resources" / "shrike.png",
                exe_dir / ".." / "share" / "shrike" / "resources" / "shrike.png",
                cwd / "resources" / "shrike.png",
                "/usr/share/icons/hicolor/256x256/apps/shrike.png",
        };

        for (const auto &candidate: candidates) {
            std::error_code ec;
            if (!std::filesystem::exists(candidate, ec)) continue;
            GError *error = nullptr;
            GdkPixbuf *pixbuf = gdk_pixbuf_new_from_file(candidate.string().c_str(), &error);
            if (pixbuf == nullptr) {
                if (error != nullptr) g_error_free(error);
                continue;
            }
            if (!gdk_pixbuf_get_has_alpha(pixbuf)) {
                GdkPixbuf *with_alpha = gdk_pixbuf_add_alpha(pixbuf, FALSE, 0, 0, 0);
                g_object_unref(pixbuf);
                pixbuf = with_alpha;
            }
            if (pixbuf == nullptr) continue;

            const int width = gdk_pixbuf_get_width(pixbuf);
            const int height = gdk_pixbuf_get_height(pixbuf);
            const int n_channels = gdk_pixbuf_get_n_channels(pixbuf);
            const int rowstride = gdk_pixbuf_get_rowstride(pixbuf);
            const guchar *pixels = gdk_pixbuf_get_pixels(pixbuf);

            std::vector<unsigned long> icon;
            icon.reserve(static_cast<size_t>(width) * height + 2);
            icon.push_back(static_cast<unsigned long>(width));
            icon.push_back(static_cast<unsigned long>(height));
            for (int y = 0; y < height; ++y) {
                const guchar *row = pixels + y * rowstride;
                for (int x = 0; x < width; ++x) {
                    const guchar *px = row + x * n_channels;
                    const unsigned long r = px[0];
                    const unsigned long g = px[1];
                    const unsigned long b = px[2];
                    const unsigned long a = n_channels >= 4 ? px[3] : 255UL;
                    icon.push_back((a << 24) | (r << 16) | (g << 8) | b);
                }
            }
            g_object_unref(pixbuf);

            XErrorTrap trap(display);
            const Atom icon_atom = XInternAtom(display, "_NET_WM_ICON", False);
            XChangeProperty(display, xwindow, icon_atom, XA_CARDINAL, 32, PropModeReplace,
                            reinterpret_cast<const unsigned char *>(icon.data()), static_cast<int>(icon.size()));

            XClassHint hint{};
            hint.res_name = const_cast<char *>("shrike");
            hint.res_class = const_cast<char *>("Shrike");
            XSetClassHint(display, xwindow, &hint);
            XFlush(display);
            return trap.Sync();
        }
        return false;
    }

    bool SetWindowTitle(NativeHandle window, const std::string &title) {
        if (!window) return false;
        Display *display = GetXDisplay();
        if (display == nullptr) return false;
        const Window xwindow = static_cast<Window>(window);
        if (!IsValidXWindow(display, xwindow)) return false;
        XErrorTrap trap(display);
        XStoreName(display, xwindow, title.c_str());
        const Atom net_wm_name = XInternAtom(display, "_NET_WM_NAME", False);
        const Atom utf8_string = XInternAtom(display, "UTF8_STRING", False);
        XChangeProperty(display, xwindow, net_wm_name, utf8_string, 8, PropModeReplace,
                        reinterpret_cast<const unsigned char *>(title.c_str()), static_cast<int>(title.size()));
        XFlush(display);
        return trap.Sync();
    }

} // namespace shrike::platform
