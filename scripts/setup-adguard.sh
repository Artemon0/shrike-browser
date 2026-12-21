#!/usr/bin/env bash
# Downloads the built-in AdGuard filter lists into third_party/adguard/filters.
# Shrike's native C++ ad blocker parses these text lists directly; the AdGuard
# browser extension is no longer bundled or loaded.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
ADGUARD_ROOT="${REPO_ROOT}/third_party/adguard"
FILTERS_DIR="${ADGUARD_ROOT}/filters"
MARKER="${ADGUARD_ROOT}/.version"
FILTERS_STR="${ADGUARD_FILTERS:-2 4 14}"
CACHE_TAG="native-v1-$(tr ' ' '\n' <<<"${FILTERS_STR}" | sort -n | tr '\n' '-' | sed 's/-$//')"

all_present=false
if [[ -f "${MARKER}" && "$(cat "${MARKER}")" == "${CACHE_TAG}" ]]; then
  all_present=true
  for id in ${FILTERS_STR}; do
    if [[ ! -f "${FILTERS_DIR}/${id}.txt" ]]; then
      all_present=false
      break
    fi
  done
fi
if [[ "${all_present}" == "true" ]]; then
  echo "AdGuard filter lists already present at ${FILTERS_DIR}"
  exit 0
fi

mkdir -p "${FILTERS_DIR}"
rm -rf "${ADGUARD_ROOT}/chrome-mv3"
for existing in "${FILTERS_DIR}"/*.txt; do
  [[ -e "${existing}" ]] || continue
  id="$(basename "${existing}" .txt)"
  if ! grep -qw "${id}" <<<"${FILTERS_STR}"; then
    rm -f "${existing}"
  fi
done

for id in ${FILTERS_STR}; do
  url="https://filters.adtidy.org/extension/chromium/filters/${id}.txt"
  destination="${FILTERS_DIR}/${id}.txt"
  temporary="${FILTERS_DIR}/${id}.txt.tmp"
  echo "Downloading AdGuard filter ${id} from ${url} ..."
  if ! curl -fL --retry 3 -o "${temporary}" "${url}"; then
    rm -f "${temporary}"
    echo "Failed to download AdGuard filter ${id}" >&2
    exit 1
  fi
  size="$(wc -c < "${temporary}")"
  if [[ "${size}" -lt 1024 ]]; then
    rm -f "${temporary}"
    echo "Downloaded AdGuard filter ${id} is unexpectedly small (${size} bytes)" >&2
    exit 1
  fi
  mv -f "${temporary}" "${destination}"
  echo "  saved ${destination} (${size} bytes)"
done

printf '%s' "${CACHE_TAG}" > "${MARKER}"
echo "AdGuard filter lists ready at ${FILTERS_DIR}"
