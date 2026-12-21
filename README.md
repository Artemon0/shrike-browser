# Shrike Browser (C++20 / Chromium)

A lightweight browser built on **Chromium (CEF — Chromium Embedded Framework)** in **C++20** for **Windows (Win32)** and **Linux (X11)**. Shrike uses Chromium's full native **Chrome-style UI** (tabs, omnibox, menus, settings, DevTools, task manager) while all visible product names and branding are overridden to **Shrike**. Ad blocking is built into the browser itself as a native C++ engine rather than a bundled browser extension.

## What is included

1. **Chromium's own interface, rebranded to Shrike**
   - The main window is created with `CEF_RUNTIME_STYLE_CHROME`, giving the real Chromium tab strip, omnibox, toolbar, menus, downloads, settings, and DevTools instead of a custom shell.
   - A `CefResourceBundleHandler` overrides Chromium's visible product strings (`IDS_PRODUCT_NAME`, window title format, about/settings labels, etc.) with **Shrike**.
   - Window titles use the format `"<page title> - Shrike"`.
   - The embedded icon (`resources/shrike.ico`, generated from `resources/shrike_orig.png`) is configured via `CefSettings.chrome_app_icon_id`, `WM_SETICON`, and an explicit Windows AppUserModelID (`Shrike.Browser`), so the taskbar shows the Shrike icon rather than Chromium's.
   - On Linux, `_NET_WM_ICON` and `WM_CLASS` are set on the top-level window from `resources/shrike.png`; the `.desktop` entry also uses the Shrike icon and name.

2. **Never opens a new window**
   - `ShrikeClient::OnBeforePopup` and `ShrikeRequestHandler::OnOpenURLFromTab` intercept `target="_blank"`, `window.open`, middle-click/Ctrl+click, and popup requests and redirect them to a **new tab in the existing window** (via the Chrome UI `IDC_NEW_TAB` command, with a same-tab fallback).
   - Chrome commands that create separate windows (`IDC_NEW_WINDOW`, incognito/isolated windows, move tab to new window, open in Chrome) are disabled and hidden from the app menu.

3. **Built-in native AdGuard ad blocker** ([adblock_engine.cpp](src/adblock_engine.cpp), [shrike_request_handler.cpp](src/shrike_request_handler.cpp), [shrike_app.cpp](src/shrike_app.cpp))
   - Runs as a browser feature, NOT as a Chromium extension: there is no AdGuard extension, no extension background/service worker, and no `--load-extension` switch. This removes the largest source of memory and startup overhead.
   - Parses official AdGuard filter list text directly in C++ and cancels blocked network requests in the browser process via `CefResourceRequestHandler::OnBeforeResourceLoad` (URL patterns, domain/third-party/resource-type options, allowlists, and `$document` page exceptions).
   - Applies cosmetic filters by injecting a small page-specific CSS stylesheet from the render process. Cosmetic selectors are loaded only in the render process, while network rules live only in the browser process, so the two rule sets are not duplicated in memory.
   - By default bundles AdGuard Base (2), AdGuard Social Media (4), and AdGuard Annoyances (14) filter lists with a compact 27 MB network engine footprint. The much larger Tracking Protection list (3) can be added by running the setup script with `ADGUARD_FILTERS="2 3 4 14"` or `-Filters 2,3,4,14`, at the cost of roughly 95 MB extra memory.
   - Chromium's built-in HTTP cache handles asset caching; the previous custom in-memory `FastAssetCache` was removed (it duplicated cache memory and could replay private responses unsafely). Chromium memory-reducing switches disable background networking, sync, component updates, translate, and spare renderer processes.
   - On first launch after filter updates, run `scripts/setup-adguard.ps1` or `scripts/setup-adguard.sh` to refresh the filter lists bundled next to the executable.
   - The built-in new tab page (`resources/newtab.html`, `styles.css`, `app.js`) shows cumulative blocked-request and loaded-rule counters, keyboard shortcuts (`/` or `Ctrl+K` to focus search, `Esc` to clear), and lets you manage a per-site allowlist. Allowlisted domains skip both network and cosmetic filtering; settings are stored in `%LOCALAPPDATA%\ShrikeBrowser\adblock_allowlist.txt` (Windows) or `~/.local/share/ShrikeBrowser/adblock_allowlist.txt` (Linux), with stats in `adblock_stats.tsv` next to it.

5. **Local new tab page** with search (DuckDuckGo, Google, Bing, Yandex), quick links, session status, and ad-blocking controls. New tabs created from the Chrome UI (Ctrl+T or the + button) and the initial launch page open `resources/newtab.html`; a command-line URL still overrides the start page.

4. **History, omnibox suggestions, and downloads** are provided by Chromium's Chrome UI/profile, stored under the Shrike user data directory (`%LOCALAPPDATA%\ShrikeBrowser\UserData` on Windows, `~/.local/share/ShrikeBrowser/UserData` on Linux).

## Requirements

- **Common:** CMake 3.21+, a C++20 compiler, Ninja (recommended), Git.
- **Windows x64:** Visual Studio 2022 (or Build Tools) with the Desktop C++ workload, or LLVM/clang-cl; PowerShell 7+ optional.
- **Linux x64:** `gcc`/`clang`, `pkg-config`, X11 development headers (`libx11-dev`), gdk-pixbuf development headers (`libgdk-pixbuf-2.0-dev`), `dpkg-deb` (optional for `.deb` packaging).
- CEF binary distribution (downloaded automatically by the setup scripts below; use version 156+ for Chrome style support).

## Build and run — Windows x64

```powershell
# 1. Download the latest stable CEF Windows x64 minimal SDK into third_party/cef
powershell -ExecutionPolicy Bypass -File scripts/setup-cef.ps1

# 2. Download the bundled AdGuard filter lists
powershell -ExecutionPolicy Bypass -File scripts/setup-adguard.ps1

# 3. Configure and build (from an x64 Developer Command Prompt or via scripts/build.ps1)
.\scripts\build.ps1
# or manually:
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_SANDBOX=OFF
cmake --build build --target shrike

# 4. Run (an optional URL opens in the first tab)
.\build\shrike.exe
```

### Windows installer

```powershell
# Stage a clean dist\shrike\ directory
.\scripts\package-windows.ps1

# Build dist\shrike-browser-1.0.6-windows-x64-setup.exe with Inno Setup 6 (winget install JRSoftware.InnoSetup)
.\installer\build-installer.ps1
```

Icons (`resources/shrike.ico`, `resources/shrike.png`) are generated from `resources/shrike_orig.png` by `scripts/generate-icons.ps1` (requires Windows PowerShell with `System.Drawing`).

## Build and run — Linux x64

```bash
# 1. Install build dependencies (Debian/Ubuntu)
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build pkg-config \
  libgtk-3-dev libgdk-pixbuf-2.0-dev \
  libx11-dev libxext-dev libxrender-dev libxi-dev libxtst-dev \
  libnss3-dev libatk1.0-dev libatk-bridge2.0-dev libcups2-dev \
  libdrm-dev libxkbcommon-dev libxcomposite-dev libxdamage-dev \
  libxfixes-dev libxrandr-dev libgbm-dev \
  libpango1.0-dev libcairo2-dev libasound2-dev

# 2. Download the latest stable CEF Linux x64 minimal SDK into third_party/cef
chmod +x scripts/setup-cef.sh scripts/setup-adguard.sh scripts/package-linux.sh
./scripts/setup-cef.sh

# 3. Download the bundled AdGuard filter lists
./scripts/setup-adguard.sh

# 4. Configure and build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_SANDBOX=OFF
cmake --build build --target shrike

# 5. Run
./build/shrike
```

### Linux packaging

```bash
./scripts/package-linux.sh
# Produces dist/shrike-browser-1.0.6-linux-x64.tar.gz and (if dpkg-deb is installed)
# dist/shrike-browser_1.0.6_amd64.deb
```

## Continuous integration and releases

`.github/workflows/release.yml` runs on pushes to `main`, on pushes of version tags (`v*`), and manually via `workflow_dispatch`:

- **Windows job:** installs CEF, configures and builds with CMake/Ninja, stages `dist/shrike`, compiles `dist/shrike-browser-1.0.6-windows-x64-setup.exe` with Inno Setup, and uploads it as a release artifact.
- **Linux job:** installs X11/gdk-pixbuf dependencies and CEF, builds, runs `scripts/package-linux.sh`, and uploads the `.tar.gz` and `.deb` artifacts.
- **Release job:** for `v*` tags only, creates a GitHub Release and attaches all built packages.

```bash
# Push the code first (this also triggers a build on main),
# then push the version tag to publish the GitHub Release:
git push origin main
git tag v1.0.6
git push origin v1.0.6
```

> If a tag was pushed in the same commit that introduced `.github/workflows/release.yml`, GitHub registers the workflow just after processing the push event and that first tag run may not appear. Push a subsequent commit/tag (or run the workflow via **Actions → Build and Release → Run workflow**).

## Project layout

- `src/` — C++20 browser code (CEF app/client, Chrome-style window setup, native AdGuard filter engine and request handler, cosmetic injection).
- `src/platform/` — platform abstraction (`platform_win32.cpp`, `platform_gtk.cpp` for Windows/Linux window branding, paths, and process helpers).
- `resources/` — original icon (`shrike_orig.png`), generated `.ico`/`.png`, Windows `.rc`, and Linux `.desktop` entry.
- `scripts/` — CEF and AdGuard filter-list setup, build, packaging, and icon generation scripts.
- `installer/` — Inno Setup / NSIS installer definitions and the standalone Win32 installer source.
- `.github/workflows/release.yml` — CI/CD build and release pipeline.

## Third-party notices

The bundled AdGuard filter lists are developed by Adguard Software Ltd and are licensed under GPL-3.0. Their source is available at <https://github.com/AdguardTeam/AdGuardFilters>.
