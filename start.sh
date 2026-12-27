#!/bin/bash
# tr4mpass -- Guided activation lock bypass wrapper
# Cross-platform OS detection, dependency installation, device
# detection, DFU guidance, and bypass execution.
#
# Helper routines live in helpers/ (os_detect, deps, device, dfu_guide,
# usbipd) so this driver stays under the 300-line-per-file limit.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BINARY="$SCRIPT_DIR/tr4mpass"
HELPERS_DIR="$SCRIPT_DIR/helpers"

# ------------------------------------------------------------------ #
# ANSI colors (needed by helpers, so initialize before sourcing).    #
# ------------------------------------------------------------------ #

if [ -t 1 ]; then
    RED='\033[0;31m'
    GREEN='\033[0;32m'
    YELLOW='\033[0;33m'
    CYAN='\033[0;36m'
    BOLD='\033[1m'
    RESET='\033[0m'
else
    RED='' GREEN='' YELLOW='' CYAN='' BOLD='' RESET=''
fi

# ------------------------------------------------------------------ #
# pkg-config dependency list.  libssh2 is consumed by the Phase 2C   #
# SSH jailbreak path; if the distro package is missing at build time #
# the production link will fail with "library not found for -lssh2". #
# Install hints are provided by the helpers for every platform.      #
# ------------------------------------------------------------------ #

PKGCONFIG_DEPS=(
    "libimobiledevice-1.0"
    "libirecovery-1.0"
    "libusb-1.0"
    "libplist-2.0"
    "openssl"
    "libcurl"
    "libssh2"
)

# ------------------------------------------------------------------ #
# Source helper functions.                                            #
# ------------------------------------------------------------------ #

for _h in os_detect.sh deps.sh device.sh dfu_guide.sh usbipd.sh; do
    if [ ! -f "$HELPERS_DIR/$_h" ]; then
        printf "[-] A required file is missing: %s\n    Try re-downloading the tool.\n" "$HELPERS_DIR/$_h" >&2
        exit 1
    fi
    # shellcheck source=helpers/os_detect.sh
    . "$HELPERS_DIR/$_h"
done
unset _h

# ------------------------------------------------------------------ #
# Main                                                                #
# ------------------------------------------------------------------ #

main() {
    print_banner
    detect_os
    preflight_wsl_path
    install_deps
    build_project

    echo ""
    echo "----------------------------------------"

    if ! wait_for_device; then
        msg_info "No phone was detected. Check the following:\n  Step 1: USB cable must support data transfer (not charge-only).\n  Step 2: Connect directly to the computer (not through a USB hub).\n  Step 3: Phone must be powered on, or in DFU mode (black screen, no logo)."
        if [ "$DETECTED_OS" = "wsl" ]; then
            msg_info "On WSL (Windows Subsystem for Linux):\n  After putting the phone in DFU mode, re-share it by running in PowerShell:\n    usbipd attach --wsl --busid <BUSID>"
        fi
        exit 1
    fi

    # Only parse detailed info if device is in normal mode
    # (DFU mode devices cannot be queried via lockdownd).
    if [ "$DEVICE_MODE" = "normal" ]; then
        msg_info "Reading information from your phone..."
        parse_device_info
        display_device_info
        gate_support
    else
        # DFU mode -- query CPID from serial descriptor to determine path
        msg_info "Phone is in DFU mode (black screen, no logo). Reading chip info..."
        parse_device_info

        # Derive real support status from parsed CPID
        if [ -z "$DEV_CPID" ] || [ "$DEV_CPID" = "0x0000" ]; then
            msg_err "Could not read your phone's chip information.\n  Your phone may not be fully in DFU mode (black screen, no logo)."
            msg_info "Please try entering DFU mode again:"
            msg_info "  If your phone has a Home button:"
            msg_info "    Step 1: Hold Power + Home for 10 seconds"
            msg_info "    Step 2: Let go of Power, keep holding Home for 5 more seconds"
            msg_info "  If your phone has Face ID (no Home button):"
            msg_info "    Step 1: Quick-press Volume Up, then Volume Down"
            msg_info "    Step 2: Hold the Side button until the screen goes black"
            msg_info "    Step 3: Hold Side + Volume Down for 5 seconds"
            msg_info "    Step 4: Let go of Side, keep holding Volume Down for 10 seconds"
            msg_info "  The screen must stay completely BLACK (no Apple logo)."
            msg_info "If your computer is blocking USB access to the phone,\n  run the tool with administrator rights: sudo ./start.sh"
            exit 1
        fi

        echo ""
        echo "========================================"
        echo "  Device Information"
        echo "========================================"
        printf "  %-12s %s\n" "Mode:"   "DFU"
        printf "  %-12s %s\n" "Chip:"   "${DEV_CHIP_NAME:-(unknown)} (CPID: ${DEV_CPID:-(unknown)})"
        printf "  %-12s %s\n" "Bypass:" "$DEV_BYPASS"
        printf "  %-12s %s\n" "Status:" "$DEV_STATUS"
        echo "========================================"
        echo ""

        if [ "$DEV_STATUS" = "UNSUPPORTED" ]; then
            msg_err "Could not identify this device.\n  Supported: A5-A11 (iPhone 5s through iPhone X) and A12+ (iOS 12-26.1).\n  Your device was detected as: ${DEV_CHIP_NAME:-(unknown)} (chip ID: ${DEV_CPID:-(unknown)})"
            msg_info "If this seems wrong, try:\n  Step 1: Re-enter DFU mode (screen must be completely black).\n  Step 2: Use a data-capable USB cable (not charge-only)."
            exit 1
        fi

        msg_ok "Device is supported. Ready to proceed."
    fi

    # ------------------------------------------------------------ #
    # Pre-bypass warning: tethered nature + cellular limitations.    #
    # ------------------------------------------------------------ #
    printf '\n'
    msg_warn "--- IMPORTANT ---"
    msg_warn "This bypass is TETHERED: it is lost on every reboot."
    case "${DEV_BYPASS:-}" in
        *"Path A"*)
            msg_warn "On A7/A8 devices: cellular, iMessage, and FaceTime will not work after bypass."
            ;;
    esac
    if [ -t 0 ]; then
        printf "${BOLD}Press Enter to continue or Ctrl+C to cancel.${RESET}\n"
        read -r _
    fi

    echo ""
    msg_info "Starting the bypass process..."
    echo ""

    # Final validation before exec.
    if [ ! -e "$BINARY" ]; then
        msg_err "The tool could not be built properly. Please try running it again."
        msg_info "If this keeps happening, try running 'make' to see what went wrong."
        exit 1
    fi
    if [ -d "$BINARY" ]; then
        msg_err "Something went wrong with the tool's build files."
        msg_info "To fix this, run these commands:\n  Step 1: rm -rf '$BINARY'\n  Step 2: make clean\n  Step 3: make"
        exit 1
    fi
    if [ ! -x "$BINARY" ]; then
        msg_err "The tool was built but can't be run yet.\n  To fix this, run: chmod +x $BINARY"
        exit 1
    fi

    # On WSL, keep usbipd auto-attaching the device so it stays visible
    # after each USB reset the exploit triggers.
    start_usbipd_auto_attach

    # In DFU mode on some WSL/usbipd stacks, descriptor reads can intermittently
    # fail even when lsusb still reports CPID/ECID.  If parse_device_info()
    # recovered fallback IDs, pass them explicitly unless caller already did.
    # FIX: Explicitly declare as an array first to satisfy 'set -u' when no arguments are passed
    declare -a run_args=()
    run_args=(${@+"$@"})
    local has_cpid=0
    local has_ecid=0
    local arg
    for arg in ${run_args[@]+"${run_args[@]}"}; do
        case "$arg" in
            --cpid|--cpid=*) has_cpid=1 ;;
            --ecid|--ecid=*) has_ecid=1 ;;
        esac
    done
    if [ "$DEVICE_MODE" = "dfu" ]; then
        if [ $has_cpid -eq 0 ] && [ -n "${DEV_CPID:-}" ] && [ "${DEV_CPID:-}" != "0x0000" ]; then
            run_args+=("--cpid" "$DEV_CPID")
        fi
        if [ $has_ecid -eq 0 ] && [ -n "${DEV_ECID:-}" ] && [ "${DEV_ECID:-}" != "0x0" ]; then
            run_args+=("--ecid" "$DEV_ECID")
        fi
    fi

    # Run binary (not exec so we can clean up usbipd afterwards).
    "$BINARY" ${run_args[@]+"${run_args[@]}"}
    _rc=$?
    stop_usbipd_auto_attach
    exit $_rc
}

main "$@"
