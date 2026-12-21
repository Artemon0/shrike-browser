#!/usr/bin/env bash
# Packages the Linux build of Shrike Browser into dist/:
#   - dist/shrike-browser-<version>-linux-x64.tar.gz
#   - dist/shrike-browser_<version>_amd64.deb (when dpkg-deb is available)
#
# Expects a completed build in build/ (scripts run from the repository root).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build"
DIST_DIR="${REPO_ROOT}/dist"
VERSION="${SHRIKE_VERSION:-}"
if [[ -z "${VERSION}" ]]; then
  VERSION="$(sed -n 's/^project(shrike_browser VERSION \([^ ]*\).*/\1/p' "${REPO_ROOT}/CMakeLists.txt" | head -n1)"
fi
if [[ -z "${VERSION}" ]]; then
  VERSION="1.0.6"
fi
ARCH="x64"
DEB_ARCH="amd64"

if [[ ! -x "${BUILD_DIR}/shrike" ]]; then
  echo "build/shrike not found. Build the project first." >&2
  exit 1
fi

STAGE_ROOT="$(mktemp -d)"
trap 'rm -rf "${STAGE_ROOT}"' EXIT
APP_DIR="${STAGE_ROOT}/shrike"

mkdir -p "${APP_DIR}/resources"

# Main executable.
cp "${BUILD_DIR}/shrike" "${APP_DIR}/shrike"
chmod +x "${APP_DIR}/shrike"

# CEF runtime shared libraries and data files copied next to the binary by CMake.
shopt -s nullglob
for f in "${BUILD_DIR}"/*.so "${BUILD_DIR}"/*.so.* "${BUILD_DIR}"/*.pak \
         "${BUILD_DIR}"/*.dat "${BUILD_DIR}"/*.bin "${BUILD_DIR}"/*.json \
         "${BUILD_DIR}"/chrome-sandbox; do
  [[ -e "$f" ]] || continue
  cp -a "$f" "${APP_DIR}/"
done
for d in locales swiftshader; do
  if [[ -d "${BUILD_DIR}/${d}" ]]; then
    cp -a "${BUILD_DIR}/${d}" "${APP_DIR}/"
  fi
done
shopt -u nullglob

# Bundled resources: AdGuard filter lists and app icon.
adguardSrc="${REPO_ROOT}/third_party/adguard/filters"
if [[ ! -d "${adguardSrc}" && -d "${BUILD_DIR}/resources/adguard/filters" ]]; then
  adguardSrc="${BUILD_DIR}/resources/adguard/filters"
fi
if [[ -d "${adguardSrc}" ]]; then
  mkdir -p "${APP_DIR}/resources/adguard"
  cp -a "${adguardSrc}" "${APP_DIR}/resources/adguard/filters"
else
  echo "Warning: AdGuard filter lists not found; run scripts/setup-adguard.sh before packaging." >&2
fi
if [[ -f "${REPO_ROOT}/resources/shrike.png" ]]; then
  cp "${REPO_ROOT}/resources/shrike.png" "${APP_DIR}/resources/"
fi
if [[ -f "${REPO_ROOT}/resources/newtab.html" ]]; then
  cp "${REPO_ROOT}/resources/newtab.html" "${APP_DIR}/resources/"
fi
for asset in styles.css app.js; do
  if [[ -f "${REPO_ROOT}/resources/${asset}" ]]; then
    cp "${REPO_ROOT}/resources/${asset}" "${APP_DIR}/resources/"
  fi
done

mkdir -p "${DIST_DIR}"
TARBALL="${DIST_DIR}/shrike-browser-${VERSION}-linux-${ARCH}.tar.gz"
tar -C "${STAGE_ROOT}" -czf "${TARBALL}" shrike
echo "Created ${TARBALL}"

if command -v dpkg-deb >/dev/null 2>&1; then
  DEB_ROOT="${STAGE_ROOT}/deb"
  mkdir -p \
    "${DEB_ROOT}/DEBIAN" \
    "${DEB_ROOT}/opt/shrike" \
    "${DEB_ROOT}/usr/bin" \
    "${DEB_ROOT}/usr/share/applications" \
    "${DEB_ROOT}/usr/share/icons/hicolor/256x256/apps"

  cp -a "${APP_DIR}/." "${DEB_ROOT}/opt/shrike/"
  ln -sf /opt/shrike/shrike "${DEB_ROOT}/usr/bin/shrike"
  cp "${REPO_ROOT}/resources/shrike.desktop" \
     "${DEB_ROOT}/usr/share/applications/shrike.desktop"
  cp "${REPO_ROOT}/resources/shrike.png" \
     "${DEB_ROOT}/usr/share/icons/hicolor/256x256/apps/shrike.png"

  INSTALLED_KB="$(du -sk "${DEB_ROOT}/opt" | cut -f1)"
  cat > "${DEB_ROOT}/DEBIAN/control" <<EOF
Package: shrike-browser
Version: ${VERSION}
Section: web
Priority: optional
Architecture: ${DEB_ARCH}
Depends: libgtk-3-0t64 | libgtk-3-0, libgdk-pixbuf-2.0-0t64 | libgdk-pixbuf-2.0-0, libx11-6
Installed-Size: ${INSTALLED_KB}
Maintainer: Shrike Browser <shrike@users.noreply.github.com>
Description: Fast lightweight Chromium-based web browser with built-in ad blocking
 Shrike Browser is a C++20 browser built on the Chromium Embedded Framework
 with the native Chromium UI, tabbed browsing and a built-in native AdGuard
 filter-list ad blocker.
EOF

  DEB_PATH="${DIST_DIR}/shrike-browser_${VERSION}_${DEB_ARCH}.deb"
  dpkg-deb --build "${DEB_ROOT}" "${DEB_PATH}"
  echo "Created ${DEB_PATH}"
else
  echo "dpkg-deb not found; skipping .deb package."
fi
