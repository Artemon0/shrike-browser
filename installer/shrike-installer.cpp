// Shrike Browser — standalone installer (C++20, Win32 API, no external dependencies)
// Build (x64 Developer Command Prompt):
//   cl.exe /nologo /std:c++20 /O2 /Fe:shrike-browser-1.0.5-windows-x64-setup.exe shrike-installer.cpp user32.lib gdi32.lib comctl32.lib shell32.lib ole32.lib Shlwapi.lib Version.lib advapi32.lib

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS

#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <filesystem>
#include <VersionHelpers.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "Shlwapi.lib")
#pragma comment(lib, "Version.lib")
#pragma comment(lib, "advapi32.lib")

namespace fs = std::filesystem;

static const wchar_t* APP_NAME = L"Shrike Browser";
static const wchar_t* APP_VERSION = L"1.0.5";
static const wchar_t* REG_UNINST = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Shrike Browser";
static const wchar_t* REG_PATHS = L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\shrike.exe";

static const COLORREF C_BG = RGB(24, 24, 27);
static const COLORREF C_PANEL = RGB(32, 32, 36);
static const COLORREF C_TEXT = RGB(235, 235, 240);
static const COLORREF C_MUTED = RGB(150, 150, 160);
static const COLORREF C_ACCENT = RGB(0, 120, 212);
static const COLORREF C_ACCENT_HOVER = RGB(16, 135, 225);
static const COLORREF C_BORDER = RGB(60, 60, 68);
static const COLORREF C_EDIT_BG = RGB(40, 40, 44);

static HWND hWnd, hPathEdit, hBrowseBtn, hInstallBtn, hProgress, hStatus;
static wchar_t gInstallDir[MAX_PATH] = L"";
static HFONT hFontTitle, hFontBody, hFontBtn;

static std::wstring GetExeDir() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    fs::path p(buf);
    return p.parent_path().wstring();
}

static bool IsRunningElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = sizeof(elevation);
    const bool elevated =
            GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) &&
            elevation.TokenIsElevated != 0;
    CloseHandle(token);
    return elevated;
}

static bool RelaunchElevated(int nShow) {
    wchar_t exePath[MAX_PATH];
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0) return false;
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.lpVerb = L"runas";
    info.lpFile = exePath;
    info.nShow = nShow;
    if (!ShellExecuteExW(&info)) return false;
    if (info.hProcess) CloseHandle(info.hProcess);
    return true;
}

static std::wstring DefaultInstallDir() {
    wchar_t prog[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILES, nullptr, 0, prog))) {
        return std::wstring(prog) + L"\\Shrike Browser";
    }
    return L"C:\\Program Files\\Shrike Browser";
}

static bool IsPathEmpty(const std::wstring& dir) {
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return true;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) return true;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return true;
    FindClose(h);
    return false;
}

static void SetStatus(const wchar_t* text) {
    SetWindowTextW(hStatus, text);
    InvalidateRect(hStatus, nullptr, FALSE);
}

static void CenterWindow(HWND h) {
    RECT r; GetWindowRect(h, &r);
    int w = r.right - r.left, hh = r.bottom - r.top;
    int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - hh) / 2;
    SetWindowPos(h, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

static void DrawRoundedRect(HDC hdc, int x, int y, int w, int h, int r, COLORREF fill, COLORREF border) {
    HPEN hPen = CreatePen(PS_SOLID, 1, border);
    HBRUSH hBrush = CreateSolidBrush(fill);
    HGDIOBJ oldPen = SelectObject(hdc, hPen);
    HGDIOBJ oldBrush = SelectObject(hdc, hBrush);
    RoundRect(hdc, x, y, x + w, y + h, r, r);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
    DeleteObject(hPen);
    DeleteObject(hBrush);
}

static void InstallFiles(const std::wstring& srcDir, const std::wstring& dstDir) {
    if (!CreateDirectoryW(dstDir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        SetStatus(L"Failed to create the installation directory");
        return;
    }
    std::error_code ec;
    uint64_t total = 0, done = 0;
    for (auto& r : fs::recursive_directory_iterator(srcDir, ec)) {
        if (ec) break;
        if (!r.is_regular_file()) continue;
        total += fs::file_size(r.path(), ec);
    }
    ec.clear();

    for (auto& r : fs::recursive_directory_iterator(srcDir, ec)) {
        if (ec) break;
        if (!r.is_regular_file()) continue;
        fs::path rel = fs::relative(r.path(), srcDir);
        fs::path out = dstDir / rel;
        if (out.has_parent_path()) {
            std::error_code ce;
            fs::create_directories(out.parent_path(), ce);
        }
        if (CopyFileW(r.path().c_str(), out.c_str(), FALSE)) {
            done += fs::file_size(r.path(), ec);
            int pct = total ? (int)(done * 100 / total) : 100;
            SendMessageW(hProgress, PBM_SETPOS, pct, 0);
            wchar_t status[128];
            swprintf_s(status, L"Copying: %s", rel.wstring().c_str());
            SetStatus(status);
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                DispatchMessageW(&msg);
            }
        }
    }
    SendMessageW(hProgress, PBM_SETPOS, 100, 0);
}

static void WriteUninstaller(const std::wstring& installDir) {
    wchar_t exeDir[MAX_PATH];
    GetModuleFileNameW(nullptr, exeDir, MAX_PATH);
    fs::path uninstallSrc = fs::path(exeDir).parent_path() / L"shrike-uninstall.exe";
    fs::path uninstallDst = fs::path(installDir) / L"uninstall.exe";
    if (fs::exists(uninstallSrc)) CopyFileW(uninstallSrc.c_str(), uninstallDst.c_str(), FALSE);

    HKEY hk;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, REG_PATHS, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &hk, nullptr) == ERROR_SUCCESS) {
        std::wstring exePath = installDir + L"\\shrike.exe";
        RegSetValueExW(hk, nullptr, 0, REG_SZ, (const BYTE*)exePath.c_str(),
                       (DWORD)((exePath.size() + 1) * sizeof(wchar_t)));
        RegSetValueExW(hk, L"Path", 0, REG_SZ, (const BYTE*)installDir.c_str(),
                       (DWORD)((installDir.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(hk);
    }

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, REG_UNINST, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &hk, nullptr) == ERROR_SUCCESS) {
        std::wstring unstr = L"\"" + installDir + L"\\uninstall.exe\"";
        RegSetValueExW(hk, L"DisplayName", 0, REG_SZ, (const BYTE*)APP_NAME,
                       (DWORD)((wcslen(APP_NAME) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hk, L"UninstallString", 0, REG_SZ, (const BYTE*)unstr.c_str(),
                       (DWORD)((unstr.size() + 1) * sizeof(wchar_t)));
        RegSetValueExW(hk, L"DisplayVersion", 0, REG_SZ, (const BYTE*)APP_VERSION,
                       (DWORD)((wcslen(APP_VERSION) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hk, L"InstallLocation", 0, REG_SZ, (const BYTE*)installDir.c_str(),
                       (DWORD)((installDir.size() + 1) * sizeof(wchar_t)));
        DWORD noMod = 1;
        RegSetValueExW(hk, L"NoModify", 0, REG_DWORD, (const BYTE*)&noMod, sizeof(DWORD));
        RegCloseKey(hk);
    }
}

static void DoInstall() {
    wchar_t path[MAX_PATH];
    GetWindowTextW(hPathEdit, path, MAX_PATH);
    std::wstring dir = path;
    if (dir.empty()) dir = DefaultInstallDir();

    EnableWindow(hInstallBtn, FALSE);
    SetStatus(L"Preparing...");
    SendMessageW(hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    SendMessageW(hProgress, PBM_SETPOS, 0, 0);

    std::wstring exeDir = GetExeDir();
    // Prefer the staged distribution next to the installer, then fall back to
    // a raw build directory.
    fs::path stageDir = fs::path(exeDir) / L"dist" / L"shrike";
    if (!fs::exists(stageDir)) stageDir = fs::path(exeDir) / L"shrike";
    if (!fs::exists(stageDir)) stageDir = fs::path(exeDir).parent_path() / L"dist" / L"shrike";
    if (!fs::exists(stageDir)) stageDir = fs::path(exeDir).parent_path() / L"build";

    if (!fs::exists(stageDir)) {
        SetStatus(L"Error: distribution files not found next to the installer");
        EnableWindow(hInstallBtn, TRUE);
        return;
    }

    InstallFiles(stageDir.wstring(), dir);
    WriteUninstaller(dir);

    wchar_t desktop[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_DESKTOP, nullptr, 0, desktop))) {
        std::wstring lnk = std::wstring(desktop) + L"\\Shrike Browser.lnk";
        IShellLinkW* psl;
        IPersistFile* ppf;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&psl)))) {
            psl->SetPath((dir + L"\\shrike.exe").c_str());
            psl->SetWorkingDirectory(dir.c_str());
            psl->QueryInterface(IID_PPV_ARGS(&ppf));
            ppf->Save(lnk.c_str(), TRUE);
            ppf->Release();
            psl->Release();
        }
    }

    SetStatus(L"Installation complete");
    SetWindowTextW(hInstallBtn, L"Done");
    EnableWindow(hInstallBtn, TRUE);
}

static DWORD WINAPI InstallThread(LPVOID) {
    DoInstall();
    return 0;
}

static void BrowseFolder() {
    BROWSEINFOW bi = {0};
    bi.hwndOwner = hWnd;
    bi.lpszTitle = L"Choose the Shrike Browser installation folder";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t path[MAX_PATH];
        if (SHGetPathFromIDListW(pidl, path)) {
            SetWindowTextW(hPathEdit, path);
        }
        IMalloc* im;
        if (SUCCEEDED(SHGetMalloc(&im))) { im->Free(pidl); im->Release(); }
    }
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            InitCommonControls();
            int cx = 600, cy = 460;
            RECT wr = {0, 0, cx, cy};
            AdjustWindowRect(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);
            SetWindowPos(h, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
                         SWP_NOMOVE | SWP_NOZORDER);

            hFontTitle = CreateFontW(28, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            hFontBody = CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            hFontBtn = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

            CreateWindowW(L"STATIC", L"Shrike Browser",
                          WS_CHILD | WS_VISIBLE | SS_CENTER,
                          0, 30, cx, 40, h, nullptr, nullptr, nullptr);

            CreateWindowW(L"STATIC", L"Modern Chromium (CEF) browser · installation",
                          WS_CHILD | WS_VISIBLE | SS_CENTER,
                          0, 66, cx, 22, h, nullptr, nullptr, nullptr);

            CreateWindowW(L"STATIC", L"Installation folder:",
                          WS_CHILD | WS_VISIBLE,
                          30, 110, 180, 22, h, nullptr, nullptr, nullptr);

            hPathEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", DefaultInstallDir().c_str(),
                                        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                                        30, 134, 400, 30, h, nullptr, nullptr, nullptr);
            SendMessageW(hPathEdit, WM_SETFONT, (WPARAM)hFontBody, 0);

            hBrowseBtn = CreateWindowW(L"BUTTON", L"Browse…",
                                       WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                       445, 134, 100, 30, h, (HMENU)1001, nullptr, nullptr);
            SendMessageW(hBrowseBtn, WM_SETFONT, (WPARAM)hFontBtn, 0);

            hProgress = CreateWindowExW(0, PROGRESS_CLASS, nullptr,
                                        WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
                                        30, 190, cx - 60, 14, h, nullptr, nullptr, nullptr);
            SendMessageW(hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
            SendMessageW(hProgress, PBM_SETPOS, 0, 0);

            hStatus = CreateWindowW(L"STATIC", L"Ready to install",
                                    WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
                                    30, 210, cx - 60, 24, h, nullptr, nullptr, nullptr);
            SendMessageW(hStatus, WM_SETFONT, (WPARAM)hFontBody, 0);

            hInstallBtn = CreateWindowW(L"BUTTON", L"Install",
                                        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                        cx / 2 - 75, 255, 150, 38, h, (HMENU)1002, nullptr, nullptr);
            SendMessageW(hInstallBtn, WM_SETFONT, (WPARAM)hFontBtn, 0);

            CenterWindow(h);
            break;
        }
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wp;
            HWND hw = (HWND)lp;
            if (hw == hStatus || GetDlgCtrlID(hw) == 0) {
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, C_TEXT);
                return (LRESULT)GetStockObject(NULL_BRUSH);
            }
            SetBkColor(hdc, C_BG);
            SetTextColor(hdc, C_TEXT);
            return (LRESULT)GetStockObject(NULL_BRUSH);
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wp;
            SetBkColor(hdc, C_EDIT_BG);
            SetTextColor(hdc, C_TEXT);
            return (LRESULT)CreateSolidBrush(C_EDIT_BG);
        }
        case WM_DRAWITEM: {
            DRAWITEMSTRUCT* dis = (DRAWITEMSTRUCT*)lp;
            if (dis->CtlType != ODT_BUTTON) break;
            HDC hdc = dis->hDC;
            RECT& r = dis->rcItem;
            bool hover = (dis->itemState & ODS_HOTLIGHT);
            bool pressed = (dis->itemState & ODS_SELECTED);
            COLORREF fill = pressed ? RGB(8, 100, 180) : (hover ? C_ACCENT_HOVER : C_ACCENT);
            DrawRoundedRect(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, 6, fill, fill);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(255, 255, 255));
            wchar_t txt[64];
            GetWindowTextW(dis->hwndItem, txt, 64);
            DrawTextW(hdc, txt, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            return TRUE;
        }
        case WM_COMMAND: {
            if (LOWORD(wp) == 1001) BrowseFolder();
            if (LOWORD(wp) == 1002) {
                if (GetWindowTextLengthW(hPathEdit) == 0) {
                    SetWindowTextW(hPathEdit, DefaultInstallDir().c_str());
                }
                CreateThread(nullptr, 0, InstallThread, nullptr, 0, nullptr);
            }
            break;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            break;
        default:
            return DefWindowProcW(h, msg, wp, lp);
    }
    return 0;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nShow) {
    // Writing HKLM registry keys requires administrator privileges. Request
    // elevation up front so installation does not fail partway through.
    if (!IsRunningElevated()) {
        if (RelaunchElevated(nShow)) return 0;
        MessageBoxW(nullptr,
                    L"Administrator privileges are required to install Shrike Browser.",
                    (std::wstring(APP_NAME) + L" " + APP_VERSION).c_str(),
                    MB_OK | MB_ICONERROR);
        return 1;
    }

    OleInitialize(nullptr);

    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"ShrikeInstallerClass";
    RegisterClassExW(&wc);

    const std::wstring title = std::wstring(APP_NAME) + L" " + APP_VERSION + L" - Setup";
    hWnd = CreateWindowExW(WS_EX_APPWINDOW, L"ShrikeInstallerClass",
                           title.c_str(),
                           WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                           CW_USEDEFAULT, CW_USEDEFAULT, 600, 460,
                           nullptr, nullptr, hInst, nullptr);

    ShowWindow(hWnd, nShow);
    UpdateWindow(hWnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    OleUninitialize();
    return (int)msg.wParam;
}
