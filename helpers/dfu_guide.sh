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
    msg_info "DFU entry instructions (Home button device):"
    echo ""
    echo "  1. Connect device to computer via USB"
    echo "  2. Power off the device completely"
    echo "  3. Hold Power + Home for 10 seconds"
    echo "  4. Release Power, keep holding Home for 5 more seconds"
    echo "  5. Screen must be BLACK (not Apple logo)"
    echo ""
    echo "  If you see the Apple logo, you entered recovery mode."
    echo "  Start over from step 2."
    echo ""
}

# guide_dfu_faceid -- Print DFU entry steps for Face ID / buttonless devices.
guide_dfu_faceid() {
    echo ""
    msg_info "DFU entry instructions (Face ID / no Home button device):"
    echo ""
    echo "  1. Connect device to computer via USB"
    echo "  2. Quick-press Volume Up, then Volume Down"
    echo "  3. Hold Side button until screen goes black"
    echo "  4. Hold Side + Volume Down for 5 seconds"
    echo "  5. Release Side, keep holding Volume Down for 10 seconds"
    echo "  6. Screen must be BLACK (not Apple logo)"
    echo ""
    echo "  If you see the Apple logo, you entered recovery mode."
    echo "  Start over from step 2."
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

    msg_info "Waiting for DFU mode..."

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
    msg_err "DFU mode not detected within ${DFU_ENTRY_TIMEOUT}s."
    msg_info "No device in DFU. Ensure: screen is completely black (no Apple logo), cable is data-capable, connected directly (no hub)."
    if [ "$DETECTED_OS" = "wsl" ]; then
        msg_info "WSL: re-attach after entering DFU: usbipd attach --wsl --busid <BUSID>"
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
        wait_for_dfu_entry "Path A (checkm8) requires DFU mode, but device is in normal mode."
    elif [ "$DEV_STATUS" = "SUPPORTED" ]; then
        wait_for_dfu_entry "Path B (A12+ bypass) requires DFU mode, but device is in normal mode."
    fi
}

# gate_support -- Reject unsupported devices and ensure DFU mode.
# Uses: DEV_STATUS, DEV_CPID, DEV_MODEL
# Exits: 1 if device is not in the support database
gate_support() {
    if [ "$DEV_STATUS" = "UNSUPPORTED" ]; then
        msg_err "Device ${DEV_MODEL:-(unknown)} uses chip CPID ${DEV_CPID:-(unknown)} which is not supported."
        msg_info "This tool supports A5-A11 chips (iPhone 5s through iPhone X). A12+ Path B is experimental."
        msg_info "If you believe this is wrong, re-enter DFU and check the USB cable is data-capable."
        exit 1
    fi

    handle_dfu_requirement

    msg_ok "Device is supported. Ready to proceed."
    echo ""
    printf "${BOLD}Press Enter to start bypass...${RESET}"
    read -r
}
