#!/bin/bash
# helpers/dfu_guide.sh -- DFU mode entry guidance and gating.
#
# Sourced by start.sh.  Depends on: msg_ok/msg_err/msg_info/msg_warn
# (from os_detect.sh), check_dfu (from device.sh), DEVICE_MODE,
# DEV_MODEL, DEV_CHECKM8, DEV_STATUS, DEV_CPID, DEVICE_POLL_INTERVAL.

# ------------------------------------------------------------------ #
# Constants                                                            #
# ------------------------------------------------------------------ #

# Timeout (seconds) for DFU-entry wait after user is instructed.
readonly DFU_ENTRY_TIMEOUT=120

# ------------------------------------------------------------------ #
# DFU entry detection                                                  #
# ------------------------------------------------------------------ #

# is_faceid_device -- Check if a model identifier uses Face ID.
# Args:    $1 = model string (e.g. "iPhone10,6")
# Returns: 0 if Face ID, 1 if Home button
is_faceid_device() {
    local model="$1"
    case "$model" in
        iPhone10,[36])  return 0 ;;
        iPhone1[1-9],*) return 0 ;;
        iPad8,*)        return 0 ;;
        iPad13,*)       return 0 ;;
        iPad14,*)       return 0 ;;
        *)              return 1 ;;
    esac
}

# guide_dfu_home_button -- Print DFU entry steps for Home-button devices.
guide_dfu_home_button() {
    echo ""
    msg_info "How to enter DFU mode (your phone has a Home button):"
    echo ""
    echo "  Step 1: Connect the phone to the computer via USB."
    echo "  Step 2: Power off the phone completely."
    echo "  Step 3: Hold Power + Home for 10 seconds."
    echo "  Step 4: Release Power, keep holding Home for 5 more seconds."
    echo "  Step 5: Screen must be completely BLACK (no Apple logo)."
    echo ""
    echo "  If you see the Apple logo, that is recovery mode, not DFU."
    echo "  Start over from Step 2."
    echo ""
}

# guide_dfu_faceid -- Print DFU entry steps for Face ID / buttonless devices.
guide_dfu_faceid() {
    echo ""
    msg_info "How to enter DFU mode (your phone has Face ID / no Home button):"
    echo ""
    echo "  Step 1: Connect the phone to the computer via USB."
    echo "  Step 2: Quick-press Volume Up, then Volume Down."
    echo "  Step 3: Hold the Side button until the screen goes black."
    echo "  Step 4: Hold Side + Volume Down for 5 seconds."
    echo "  Step 5: Release Side, keep holding Volume Down for 10 more seconds."
    echo "  Step 6: Screen must be completely BLACK (no Apple logo)."
    echo ""
    echo "  If you see the Apple logo, that is recovery mode, not DFU."
    echo "  Start over from Step 2."
    echo ""
}

# wait_for_dfu_entry -- Guide the user into DFU and poll until detected.
# Args:    $1 = reason string displayed before the instructions
# Sets:    DEVICE_MODE = "dfu"
# Exits:   1 if DFU is not detected within DFU_ENTRY_TIMEOUT seconds
wait_for_dfu_entry() {
    local reason="$1"
    msg_warn "$reason"
    echo ""

    if is_faceid_device "${DEV_MODEL:-}"; then
        guide_dfu_faceid
    else
        guide_dfu_home_button
    fi

    msg_info "Waiting for your phone to enter DFU mode (black screen, no logo)..."

    local elapsed=0

    while [ $elapsed -lt $DFU_ENTRY_TIMEOUT ]; do
        if check_dfu; then
            DEVICE_MODE="dfu"
            msg_ok "Device detected in DFU mode!"
            return 0
        fi
        printf "\r${CYAN}[*]${RESET} Waiting for DFU... %ds / %ds" "$elapsed" "$DFU_ENTRY_TIMEOUT"
        sleep "$DEVICE_POLL_INTERVAL"
        elapsed=$((elapsed + DEVICE_POLL_INTERVAL))
    done

    echo ""
    msg_err "Your phone didn't enter DFU mode after ${DFU_ENTRY_TIMEOUT} seconds."
    msg_info "Check the following:\n\n  Step 1: Screen must be completely black (no Apple logo).\n          If you see a logo, that is recovery mode. Try the button sequence again.\n\n  Step 2: USB cable must support data transfer (not charge-only).\n\n  Step 3: Connect directly to the computer, not through a USB hub."
    if [ "$DETECTED_OS" = "wsl" ]; then
        msg_info "Since you're using WSL (Windows Subsystem for Linux):\n  After entering DFU mode, you need to re-share the phone.\n  In Windows PowerShell (as Admin), run:\n    usbipd attach --wsl --busid <ID>"
    fi
    exit 1
}

# handle_dfu_requirement -- Prompt for DFU entry if not already in DFU.
# Uses: DEVICE_MODE, DEV_CHECKM8, DEV_STATUS
handle_dfu_requirement() {
    if [ "$DEVICE_MODE" = "dfu" ]; then
        return 0
    fi
    if [ "$DEV_CHECKM8" = "YES" ]; then
        wait_for_dfu_entry "Your phone needs to be in DFU mode (black screen, no logo) for the bypass to work. It's currently in normal mode."
    elif [ "$DEV_STATUS" = "SUPPORTED" ]; then
        wait_for_dfu_entry "Your phone needs to be in DFU mode (black screen, no logo) for the bypass to work. It's currently in normal mode."
    fi
}

# gate_support -- Reject unsupported devices and ensure DFU mode.
# Uses: DEV_STATUS, DEV_CPID, DEV_MODEL
# Exits: 1 if device is not in the support database
gate_support() {
    if [ "$DEV_STATUS" = "UNSUPPORTED" ]; then
        msg_err "Could not identify your device.\n  Detected as: ${DEV_MODEL:-(unknown)} (chip ID: ${DEV_CPID:-(unknown)})"
        msg_info "This tool supports:\n  - A5-A11 chips (iPhone 5s through iPhone X) on any iOS version\n  - A12/A13 chips (iPhone XS/11) via Path C (usbliter8, RP2350 hardware required)\n  - A12+ chips (iPhone XS and newer) on iOS 12 through 26.1 via Path B"
        msg_info "If you think this is a mistake:\n\n  Step 1: Re-enter DFU mode (screen must be completely black).\n\n  Step 2: Make sure the USB cable supports data transfer (not charge-only)."
        exit 1
    fi

    handle_dfu_requirement

    msg_ok "Device is supported. Ready to proceed."
    echo ""
    printf "${BOLD}Press Enter to start bypass...${RESET}"
    read -r
}
