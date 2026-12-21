#pragma once

#include <cstdint>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace shrike::platform {

// Native handle used to embed a CEF browser window.
// Windows: HWND. Linux: X11 Window (XID).
#ifdef _WIN32
    using NativeHandle = HWND;
#else
    using NativeHandle = unsigned long;
#endif

    // Describes where the active browser's content view should be placed.
    struct ContentArea {
        NativeHandle parent = 0;
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
    };

    // Directory where the browser stores user data (cache, history, ...).
    std::string UserDataDir();

    // Path of the persisted browsing history file.
    std::string HistoryFilePath();

    // Directory that contains the bundled AdGuard filter lists
    // (resources/adguard/filters).
    std::string AdGuardFiltersDir();

    // Path to the bundled local new tab page (resources/newtab.html).
    std::string NewTabPagePath();

    // file:// URL of the bundled local new tab page, or an empty string.
    std::string NewTabPageUrl();

    // Per-user ad-blocking settings and statistics files.
    std::string AdblockAllowlistPath();
    std::string AdblockStatsPath();

    // Performs early, platform-specific process configuration (DPI awareness,
    // AppUserModelID, ...). Call once at startup.
    void ConfigureProcess();

    // Milliseconds from a monotonic clock.
    uint64_t NowMs();

    // Human readable summary of the browser's process tree memory usage,
    // for example "123.4 MB - 7 proc".
    std::string ProcessTreeMemoryLabel();

    // Native child window helpers used to embed CEF browsers.
    void ShowChildWindow(NativeHandle child, bool show);
    void MoveChildWindow(NativeHandle child, int x, int y, int width, int height);

    // Applies the Shrike icon and taskbar identity to a top-level native window.
    // Returns false if the handle is not a valid native window yet.
    bool ApplyWindowBranding(NativeHandle window);

    // Sets the title of a top-level native window. Returns false if the handle
    // is not a valid native window yet.
    bool SetWindowTitle(NativeHandle window, const std::string &title);

#ifdef _WIN32
    // UTF-8 <-> UTF-16 conversion helpers (the Windows UI uses wide strings).
    std::wstring Widen(const std::string &utf8);
    std::string Narrow(const std::wstring &wide);
#endif

} // namespace shrike::platform
