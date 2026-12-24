#!/bin/bash
# tools/diagnose-apple-usb.sh -- Apple USB diagnostics for tr4mpass.
#
# Detects the platform (Linux / WSL2 / macOS), probes for Apple DFU and
# Recovery USB devices, and prints actionable diagnostics for common
# failure modes (permissions, missing udev rules, usbipd state).
#
# Usage:  ./tools/diagnose-apple-usb.sh [-v|--verbose]

set -euo pipefail

# ------------------------------------------------------------------ #
# ANSI colours                                                        #
# ------------------------------------------------------------------ #

if [ -t 1 ]; then
    RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[0;33m'
    CYAN='\033[0;36m'; BOLD='\033[1m'; RESET='\033[0m'
else
    RED='' GREEN='' YELLOW='' CYAN='' BOLD='' RESET=''
fi

ok()   { printf "${GREEN}[+]${RESET} %s\n" "$1"; }
err()  { printf "${RED}[-]${RESET} %s\n" "$1"; }
info() { printf "${CYAN}[*]${RESET} %s\n" "$1"; }
warn() { printf "${YELLOW}[!]${RESET} %s\n" "$1"; }

VERBOSE=0
[ "${1:-}" = "-v" ] || [ "${1:-}" = "--verbose" ] && VERBOSE=1

# Apple USB vendor ID and known DFU/Recovery product IDs.
APPLE_VID="05ac"
DFU_PID="1227"
# Recovery-mode PIDs: 1280 (generic), 1281, 1282, 1283.
RECOVERY_PIDS="1280 1281 1282 1283"
ALL_PIDS="$DFU_PID $RECOVERY_PIDS"

FOUND_ISSUES=0

# ------------------------------------------------------------------ #
# Platform detection                                                   #
# ------------------------------------------------------------------ #

detect_platform() {
    local kernel
    kernel="$(uname -s)"
    case "$kernel" in
        Darwin) PLATFORM="macos" ;;
        Linux)
            if [ -n "${WSL_DISTRO_NAME:-}" ] || grep -qi microsoft /proc/version 2>/dev/null; then
                PLATFORM="wsl"
            else
                PLATFORM="linux"
            fi
            ;;
        *)
            err "Unsupported platform: $kernel"
            exit 1
            ;;
    esac
    ok "Platform: $PLATFORM"
}

# ------------------------------------------------------------------ #
# Apple USB device scan                                                #
# ------------------------------------------------------------------ #

scan_apple_usb() {
    printf "\n${BOLD}--- Apple USB device scan ---${RESET}\n"
    local found=0

    case "$PLATFORM" in
        linux|wsl)
            if ! command -v lsusb >/dev/null 2>&1; then
                err "lsusb not found. Install usbutils: sudo apt install usbutils"
                FOUND_ISSUES=$((FOUND_ISSUES + 1))
                return
            fi
            local lsusb_out
            lsusb_out="$(lsusb 2>/dev/null || true)"
            for pid in $ALL_PIDS; do
                if echo "$lsusb_out" | grep -qi "${APPLE_VID}:${pid}"; then
                    ok "Found Apple device ${APPLE_VID}:${pid}"
                    found=1
                    if [ "$pid" = "$DFU_PID" ]; then
                        ok "  -> DFU mode device"
                    else
                        info "  -> Recovery mode device (PID $pid)"
                    fi
                fi
            done
            [ "$VERBOSE" -eq 1 ] && {
                info "Full Apple USB entries:"
                echo "$lsusb_out" | grep -i "$APPLE_VID" || info "  (none)"
            }
            ;;
        macos)
            local profiler_out=""
            # macOS 26+ uses SPUSBHostDataType; older uses SPUSBDataType.
            profiler_out="$(system_profiler SPUSBHostDataType 2>/dev/null || \
                           system_profiler SPUSBDataType 2>/dev/null || true)"
            for pid in $ALL_PIDS; do
                if echo "$profiler_out" | grep -qi "0x${pid}"; then
                    ok "Found Apple device with PID 0x${pid}"
                    found=1
                fi
            done
            [ "$VERBOSE" -eq 1 ] && {
                info "USB profiler excerpt:"
                echo "$profiler_out" | grep -iA2 "apple\|${APPLE_VID}" | head -20 || info "  (none)"
            }
            ;;
    esac

    if [ "$found" -eq 0 ]; then
        warn "No Apple DFU or Recovery USB device detected."
        FOUND_ISSUES=$((FOUND_ISSUES + 1))
    fi
}

# ------------------------------------------------------------------ #
# Platform-specific diagnostics                                        #
# ------------------------------------------------------------------ #

check_linux() {
    printf "\n${BOLD}--- Linux diagnostics ---${RESET}\n"

    # libusb
    if ldconfig -p 2>/dev/null | grep -q libusb-1.0; then
        ok "libusb-1.0 shared library found"
    else
        err "libusb-1.0 not found. Install: sudo apt install libusb-1.0-0"
        FOUND_ISSUES=$((FOUND_ISSUES + 1))
    fi

    # udev rules
    local udev_ok=0
    for d in /etc/udev/rules.d /lib/udev/rules.d /usr/lib/udev/rules.d; do
        if [ -d "$d" ] && grep -rlq "$APPLE_VID" "$d" 2>/dev/null; then
            ok "Apple udev rule found in $d"
            udev_ok=1
            break
        fi
    done
    if [ "$udev_ok" -eq 0 ]; then
        warn "No Apple udev rule detected. Non-root users may lack USB access."
        info "  Fix: sudo cp 99-apple-dfu.rules /etc/udev/rules.d/"
        info "       sudo udevadm control --reload"
        FOUND_ISSUES=$((FOUND_ISSUES + 1))
    fi

    # Permission check on the DFU device node
    local devnode
    devnode="$(find /dev/bus/usb -name '*' -exec sh -c \
        'cat "$1/idVendor" 2>/dev/null | grep -qi "'"$APPLE_VID"'" && echo "$1"' _ {} \; 2>/dev/null | head -1)"
    if [ -n "$devnode" ]; then
        if [ -r "$devnode" ] && [ -w "$devnode" ]; then
            ok "USB device node $devnode is accessible"
        else
            err "USB device node $devnode: permission denied"
            info "  Run with sudo, or install udev rules (see above)."
            FOUND_ISSUES=$((FOUND_ISSUES + 1))
        fi
    fi
}

check_wsl() {
    printf "\n${BOLD}--- WSL diagnostics ---${RESET}\n"

    # Check usbipd availability
    if command -v usbipd.exe >/dev/null 2>&1 || \
       usbipd.exe --version >/dev/null 2>&1; then
        ok "usbipd-win is reachable from WSL"
        if [ "$VERBOSE" -eq 1 ]; then
            info "usbipd device list:"
            usbipd.exe list 2>/dev/null || warn "  Could not list usbipd devices"
        fi
    else
        err "usbipd-win not found. Install in Windows: winget install usbipd"
        FOUND_ISSUES=$((FOUND_ISSUES + 1))
    fi

    # Also run Linux checks (libusb, udev)
    check_linux
}

check_macos() {
    printf "\n${BOLD}--- macOS diagnostics ---${RESET}\n"

    # IOKit framework (always present, but verify IOUSBHostDevice)
    if ioreg -c IOUSBHostDevice >/dev/null 2>&1; then
        ok "IOKit USB host interface available"
    else
        warn "IOKit IOUSBHostDevice query failed"
        FOUND_ISSUES=$((FOUND_ISSUES + 1))
    fi

    # Homebrew libusb
    if brew list libusb >/dev/null 2>&1; then
        ok "libusb installed via Homebrew"
    elif [ -f /usr/local/lib/libusb-1.0.dylib ] || [ -f /opt/homebrew/lib/libusb-1.0.dylib ]; then
        ok "libusb-1.0 dylib found"
    else
        warn "libusb not found via Homebrew. Install: brew install libusb"
        FOUND_ISSUES=$((FOUND_ISSUES + 1))
    fi
}

# ------------------------------------------------------------------ #
# Summary                                                              #
# ------------------------------------------------------------------ #

print_summary() {
    printf "\n${BOLD}--- Summary ---${RESET}\n"
    if [ "$FOUND_ISSUES" -eq 0 ]; then
        ok "No issues detected. USB stack looks healthy."
    else
        warn "$FOUND_ISSUES issue(s) found. Review the messages above."
    fi
}

# ------------------------------------------------------------------ #
# Main                                                                 #
# ------------------------------------------------------------------ #

printf "${BOLD}tr4mpass USB diagnostic tool${RESET}\n\n"
detect_platform
scan_apple_usb

case "$PLATFORM" in
    linux) check_linux ;;
    wsl)   check_wsl ;;
    macos) check_macos ;;
esac

print_summary
exit "$( [ "$FOUND_ISSUES" -eq 0 ] && echo 0 || echo 1 )"
