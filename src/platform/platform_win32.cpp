#include "platform/platform.h"

#include <wtypes.h>
#include <propkey.h>
#include <propvarutil.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <unordered_set>
#include <vector>

namespace shrike::platform {
    namespace {

        std::wstring GetEnvWide(const wchar_t *name) {
            const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
            if (needed == 0) return {};
            std::wstring value(needed, L'\0');
            const DWORD written = GetEnvironmentVariableW(name, value.data(), needed);
            value.resize(written);
            return value;
        }

        std::filesystem::path GetExecutableDir() {
            std::wstring buffer(MAX_PATH, L'\0');
            for (;;) {
                const DWORD len = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
                if (len == 0) return std::filesystem::current_path();
                if (len < buffer.size()) {
                    buffer.resize(len);
                    break;
                }
                buffer.resize(buffer.size() * 2);
            }
            return std::filesystem::path(buffer).parent_path();
        }

        std::filesystem::path GetLocalAppDataDir() {
            const std::wstring env = GetEnvWide(L"LOCALAPPDATA");
            if (!env.empty()) return std::filesystem::path(env);

            PWSTR known = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &known)) && known != nullptr) {
                std::filesystem::path result(known);
                CoTaskMemFree(known);
                return result;
            }
            return std::filesystem::current_path();
        }

    } // namespace

    std::string UserDataDir() {
        const std::filesystem::path dir = GetLocalAppDataDir() / L"ShrikeBrowser" / L"UserData";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return Narrow(dir.wstring());
    }

    std::string HistoryFilePath() {
        const std::filesystem::path dir = GetLocalAppDataDir() / L"ShrikeBrowser";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return Narrow((dir / L"history.tsv").wstring());
    }

    std::string AdGuardFiltersDir() {
        const std::filesystem::path exe_dir = GetExecutableDir();
        const std::filesystem::path cwd = std::filesystem::current_path();
        const std::vector<std::filesystem::path> candidates = {
                exe_dir / L"resources" / L"adguard" / L"filters",
                exe_dir.parent_path() / L"resources" / L"adguard" / L"filters",
                exe_dir.parent_path().parent_path() / L"resources" / L"adguard" / L"filters",
                cwd / L"resources" / L"adguard" / L"filters",
        };
        for (const auto &candidate: candidates) {
            std::error_code ec;
            if (std::filesystem::is_directory(candidate, ec)) {
                return Narrow(candidate.wstring());
            }
        }
        return {};
    }

    std::string NewTabPagePath() {
        const std::filesystem::path exe_dir = GetExecutableDir();
        const std::filesystem::path cwd = std::filesystem::current_path();
        const std::vector<std::filesystem::path> candidates = {
                exe_dir / L"resources" / L"newtab.html",
                exe_dir.parent_path() / L"resources" / L"newtab.html",
                exe_dir.parent_path().parent_path() / L"resources" / L"newtab.html",
                cwd / L"resources" / L"newtab.html",
        };
        for (const auto &candidate: candidates) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(candidate, ec)) {
                return Narrow(std::filesystem::weakly_canonical(candidate, ec).wstring());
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
            if (c == '\\') c = '/';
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
        const std::filesystem::path dir = GetLocalAppDataDir() / L"ShrikeBrowser";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return Narrow((dir / L"adblock_allowlist.txt").wstring());
    }

    std::string AdblockStatsPath() {
        const std::filesystem::path dir = GetLocalAppDataDir() / L"ShrikeBrowser";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return Narrow((dir / L"adblock_stats.tsv").wstring());
    }

    void ConfigureProcess() {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        // Give the process its own taskbar identity so the window shows the
        // Shrike icon instead of being grouped under another application.
        SetCurrentProcessExplicitAppUserModelID(L"Shrike.Browser");
    }

    uint64_t NowMs() { return static_cast<uint64_t>(GetTickCount64()); }

    std::string ProcessTreeMemoryLabel() {
        const DWORD root_pid = GetCurrentProcessId();
        std::unordered_set<DWORD> tree_pids{root_pid};

        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        std::vector<PROCESSENTRY32W> procs;
        if (snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W pe{};
            pe.dwSize = sizeof(pe);
            if (Process32FirstW(snap, &pe)) {
                do {
                    procs.push_back(pe);
                } while (Process32NextW(snap, &pe));
            }
            CloseHandle(snap);
        }

        bool added = true;
        while (added) {
            added = false;
            for (const auto &pe: procs) {
                if (tree_pids.count(pe.th32ParentProcessID) && !tree_pids.count(pe.th32ProcessID)) {
                    tree_pids.insert(pe.th32ProcessID);
                    added = true;
                }
            }
        }

        SIZE_T total_bytes = 0;
        for (DWORD pid: tree_pids) {
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
            if (h) {
                PROCESS_MEMORY_COUNTERS pmc{};
                if (GetProcessMemoryInfo(h, &pmc, sizeof(pmc))) {
                    total_bytes += pmc.WorkingSetSize;
                }
                CloseHandle(h);
            }
        }

        const double mb = static_cast<double>(total_bytes) / (1024.0 * 1024.0);
        char buf[64];
        snprintf(buf, sizeof(buf), "%.1f MB - %zu proc", mb, tree_pids.size());
        return buf;
    }

    void ShowChildWindow(NativeHandle child, bool show) {
        if (!child) return;
        ShowWindow(child, show ? SW_SHOWNA : SW_HIDE);
    }

    void MoveChildWindow(NativeHandle child, int x, int y, int width, int height) {
        if (!child) return;
        SetWindowPos(child, nullptr, x, y, std::max(1, width), std::max(1, height), SWP_NOZORDER | SWP_NOACTIVATE);
    }

    bool ApplyWindowBranding(NativeHandle window) {
        if (!window) return false;
        HWND root = GetAncestor(window, GA_ROOT);
        if (!root) root = window;

        HINSTANCE instance = GetModuleHandleW(nullptr);
        const int big_cx = GetSystemMetrics(SM_CXICON);
        const int big_cy = GetSystemMetrics(SM_CYICON);
        const int small_cx = GetSystemMetrics(SM_CXSMICON);
        const int small_cy = GetSystemMetrics(SM_CYSMICON);

        HICON icon_big = static_cast<HICON>(
                LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, big_cx, big_cy, LR_DEFAULTCOLOR));
        HICON icon_small = static_cast<HICON>(
                LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, small_cx, small_cy, LR_DEFAULTCOLOR));

        if (icon_big) {
            SendMessageW(root, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon_big));
        }
        if (icon_small) {
            SendMessageW(root, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon_small));
        }

        // Give the window its own taskbar identity; this overrides the AppUserModelID
        // that Chromium sets on its Chrome-style windows.
        IPropertyStore *store = nullptr;
        if (SUCCEEDED(SHGetPropertyStoreForWindow(root, IID_PPV_ARGS(&store))) && store != nullptr) {
            PROPVARIANT id;
            PropVariantInit(&id);
            if (SUCCEEDED(InitPropVariantFromString(L"Shrike.Browser", &id))) {
                store->SetValue(PKEY_AppUserModel_ID, id);
                PropVariantClear(&id);
            }
            store->Commit();
            store->Release();
        }

        SetWindowPos(root, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        return true;
    }

    bool SetWindowTitle(NativeHandle window, const std::string &title) {
        if (!window) return false;
        HWND root = GetAncestor(window, GA_ROOT);
        if (!root) root = window;
        const std::wstring wide = Widen(title);
        return SetWindowTextW(root, wide.c_str()) != 0;
    }

    std::wstring Widen(const std::string &utf8) {
        if (utf8.empty()) return {};
        const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
        if (needed <= 0) return {};
        std::wstring out(static_cast<size_t>(needed), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
        return out;
    }

    std::string Narrow(const std::wstring &wide) {
        if (wide.empty()) return {};
        const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0,
                                               nullptr, nullptr);
        if (needed <= 0) return {};
        std::string out(static_cast<size_t>(needed), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr,
                            nullptr);
        return out;
    }

} // namespace shrike::platform
