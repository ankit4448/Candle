#!/usr/bin/env bash
set -euo pipefail

REPOSITORY="ankit4448/Candle"
PACKAGE_NAME="smart-pcb-cnc-rpi-arm64.deb"
DOWNLOAD_URL="https://github.com/${REPOSITORY}/releases/latest/download/${PACKAGE_NAME}"

fail() {
    echo "ERROR: $*" >&2
    exit 1
}

if ! command -v dpkg >/dev/null 2>&1; then
    fail "This installer requires a Debian-based Raspberry Pi OS."
fi

if [[ "$(dpkg --print-architecture)" != "arm64" ]]; then
    fail "64-bit ARM64 Raspberry Pi OS is required. Detected: $(dpkg --print-architecture)"
fi

if [[ -r /etc/os-release ]]; then
    # shellcheck disable=SC1091
    source /etc/os-release
    case "${VERSION_CODENAME:-}" in
        bookworm|trixie) ;;
        *)
            fail "Supported Raspberry Pi OS versions are 64-bit Bookworm and Trixie. Detected: ${VERSION_CODENAME:-unknown}"
            ;;
    esac
fi

if pgrep -x "MakeDIY" >/dev/null 2>&1; then
    fail "Close the Smart PCB CNC application before updating, then run this script again."
fi

command -v curl >/dev/null 2>&1 || fail "curl is not installed. Run: sudo apt install curl"
command -v sudo >/dev/null 2>&1 || [[ "${EUID}" -eq 0 ]] || fail "sudo is required."

if [[ "${EUID}" -ne 0 ]]; then
    sudo -v
    SUDO=(sudo)
else
    SUDO=()
fi

TEMP_DIR="$(mktemp -d)"
trap 'rm -rf "${TEMP_DIR}"' EXIT
PACKAGE_PATH="${TEMP_DIR}/${PACKAGE_NAME}"

echo "Downloading the latest Smart PCB CNC Raspberry Pi package..."
curl --fail --location --retry 2 --output "${PACKAGE_PATH}" "${DOWNLOAD_URL}" ||
    fail "Could not download the latest package. Check that the Raspberry Pi build workflow has completed successfully and that this Pi has internet access."

PACKAGE_ARCH="$(dpkg-deb -f "${PACKAGE_PATH}" Architecture)"
[[ "${PACKAGE_ARCH}" == "arm64" ]] || fail "Downloaded package is not an ARM64 build."

echo "Installing/updating Smart PCB CNC..."
"${SUDO[@]}" apt-get update
"${SUDO[@]}" apt-get install -y "${PACKAGE_PATH}"

MAINTENANCE_USER="${SUDO_USER:-${USER:-}}"
if [[ -n "${MAINTENANCE_USER}" && "${MAINTENANCE_USER}" != "root" ]] &&
   id "${MAINTENANCE_USER}" >/dev/null 2>&1; then
    "${SUDO[@]}" usermod -a -G smartpcb-maintenance "${MAINTENANCE_USER}"
fi

echo
echo "Smart PCB CNC is installed/updated."
echo "Maintenance authentication service has been installed."
echo "Sign out and sign in again once so the desktop user receives the smartpcb-maintenance group."
echo "Then provision the engineer password with: sudo /usr/sbin/smart-pcb-cnc-maintenance-setup"
echo "Open the machine UI from the desktop's Return to Smart PCB CNC (Engineer) launcher."
echo "Your ~/CNC/Jobs files and user settings are not removed by this update."
