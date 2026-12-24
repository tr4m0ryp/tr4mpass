#!/bin/bash
# helpers/device.sh -- Device detection, info parsing, and USB checks.
#
# Sourced by start.sh.  Depends on: msg_ok/msg_err/msg_info/msg_warn
# (from os_detect.sh), DETECTED_OS, BINARY, DEVICE_MODE.

# ------------------------------------------------------------------ #
# Constants                                                            #
# ------------------------------------------------------------------ #

# Timeout (seconds) for initial device detection poll.
readonly DEVICE_WAIT_TIMEOUT=60

# Polling interval (seconds) between USB bus scans.
readonly DEVICE_POLL_INTERVAL=2

# ------------------------------------------------------------------ #
# USB device checks                                                    #
# ------------------------------------------------------------------ #

# check_dfu -- Test whether an Apple DFU-mode device is on the USB bus.
# Returns: 0 if found, 1 otherwise
check_dfu() {
    case "$DETECTED_OS" in
        macos)
            # macOS 26+ replaced SPUSBDataType with SPUSBHostDataType.
            # Try the new name first, fall back to the legacy one.
            if system_profiler SPUSBHostDataType 2>/dev/null | grep -q "0x1227"; then
                return 0
            fi
            system_profiler SPUSBDataType 2>/dev/null | grep -q "0x1227"
            return $?
            ;;
        linux|wsl)
            if command -v lsusb >/dev/null 2>&1; then
                lsusb 2>/dev/null | grep -q "05ac:1227"
                return $?
            fi
            return 1
            ;;
    esac
    return 1
}

# check_normal -- Test whether a normal-mode iOS device is visible via lockdownd.
# Requires usbmuxd to be running.
# Returns: 0 if at least one device is found, 1 otherwise
check_normal() {
    if command -v idevice_id >/dev/null 2>&1; then
        local devices
        devices="$(idevice_id -l 2>/dev/null || true)"
        if [ -n "$devices" ]; then
            return 0
        fi
    fi
    return 1
}

# check_wsl_usb_passthrough -- Print usbipd-win passthrough instructions.
# WSL cannot see USB devices natively; usbipd-win must bind and attach
# the device from the Windows host.  After entering DFU the device
# re-enumerates, so usbipd attach must be re-run.
check_wsl_usb_passthrough() {
    msg_warn "WSL detected but no Apple DFU device in lsusb. You need usbipd-win."
    echo ""
    echo "  Steps (run in Windows PowerShell as Administrator):"
    echo "  1. usbipd list              # find your Apple device bus ID"
    echo "  2. usbipd bind --busid <ID> # bind it for sharing"
    echo "  3. usbipd attach --wsl --busid <ID>"
    echo "  4. After entering DFU, re-attach (device re-enumerates on USB reset)."
    echo ""
    echo "  Install usbipd if missing: winget install usbipd"
    echo ""
    if lsusb 2>/dev/null | grep -q "05ac"; then
        msg_ok "Apple device visible via lsusb -- USB passthrough is working."
    else
        msg_err "No Apple USB device visible in WSL. Complete the passthrough steps above."
    fi
}

# ensure_usbmuxd -- Start usbmuxd if it is not already running.
# Non-fatal: if it cannot be started, check_normal will simply fail.
ensure_usbmuxd() {
    if ! command -v usbmuxd >/dev/null 2>&1; then
        return 0
    fi
    if ! pgrep -x usbmuxd >/dev/null 2>&1; then
        msg_info "usbmuxd not running, attempting to start it..."
        sudo -n usbmuxd 2>/dev/null || usbmuxd 2>/dev/null || true
        sleep 1
        if pgrep -x usbmuxd >/dev/null 2>&1; then
            msg_ok "usbmuxd started."
        else
            msg_warn "Could not start usbmuxd. Normal-mode detection may not work. Try: sudo usbmuxd"
        fi
    fi
}

# wait_for_device -- Poll for a connected iOS device (DFU or normal mode).
# Sets:    DEVICE_MODE ("dfu" | "normal")
# Returns: 0 if a device is found, 1 on timeout
wait_for_device() {
    local elapsed=0

    msg_info "Connect your iOS device via USB cable."
    echo ""

    if [ "$DETECTED_OS" = "linux" ] || [ "$DETECTED_OS" = "wsl" ]; then
        ensure_usbmuxd
    fi

    if [ "$DETECTED_OS" = "wsl" ]; then
        check_wsl_usb_passthrough
        echo ""
    fi

    while [ $elapsed -lt $DEVICE_WAIT_TIMEOUT ]; do
        if check_dfu; then
            DEVICE_MODE="dfu"
            echo ""
            msg_ok "Device detected in DFU mode!"
            return 0
        fi
        if check_normal; then
            DEVICE_MODE="normal"
            echo ""
            msg_ok "Device detected in normal mode!"
            return 0
        fi
        printf "\r${CYAN}[*]${RESET} Waiting for device... %ds / %ds" "$elapsed" "$DEVICE_WAIT_TIMEOUT"
        sleep "$DEVICE_POLL_INTERVAL"
        elapsed=$((elapsed + DEVICE_POLL_INTERVAL))
    done

    echo ""
    msg_err "No device detected within ${DEVICE_WAIT_TIMEOUT}s."
    msg_info "Check: (1) screen is completely black (no Apple logo), (2) USB cable is data-capable, (3) connected directly (no hub)."
    if [ "$DETECTED_OS" = "wsl" ]; then
        msg_info "WSL: re-attach with usbipd after entering DFU (device re-enumerates)."
    fi
    msg_info "USB permission denied? Run with sudo, or: sudo cp 99-apple-dfu.rules /etc/udev/rules.d/ && sudo udevadm control --reload"
    return 1
}

# ------------------------------------------------------------------ #
# DFU serial parsing                                                   #
# ------------------------------------------------------------------ #

# read_dfu_serial_from_lsusb -- Parse CPID/ECID from the lsusb DFU
# iSerial descriptor string (e.g. "CPID:8010 ... ECID:00...").
# Sets:    DEV_SERIAL, DEV_CPID, DEV_ECID
# Returns: 0 if a DFU serial with CPID was found, 1 otherwise
read_dfu_serial_from_lsusb() {
    local serial
    serial="$(
        lsusb -v -d 05ac:1227 2>/dev/null |
        sed -n 's/.*iSerial[[:space:]]\+[0-9]\+[[:space:]]\+//p' |
        grep 'CPID:' | head -n1
    )"
    if [ -z "$serial" ]; then
        return 1
    fi
    DEV_SERIAL="$serial"
    DEV_CPID="$(printf '%s\n' "$serial" | sed -n 's/.*CPID:\([0-9A-Fa-f]\+\).*/0x\1/p')"
    DEV_ECID="$(printf '%s\n' "$serial" | sed -n 's/.*ECID:\([0-9A-Fa-f]\+\).*/0x\1/p')"
    return 0
}

# ------------------------------------------------------------------ #
# Device info parsing                                                  #
# ------------------------------------------------------------------ #

# parse_device_info -- Populate DEV_* globals from DFU serial or binary query.
# In DFU mode, prefers lsusb parsing to avoid consuming a libusb session
# before the exploit.  Falls back to the tr4mpass binary --detect-only.
# Sets: DEV_MODEL, DEV_CHIP_NAME, DEV_CPID, DEV_ECID, DEV_IOS,
#       DEV_SERIAL, DEV_IMEI, DEV_CHECKM8, DEV_DFU, DEV_BYPASS, DEV_STATUS
parse_device_info() {
    local output

    DEV_MODEL="" DEV_CHIP_NAME="" DEV_CPID="" DEV_ECID="" DEV_IOS=""
    DEV_SERIAL="" DEV_IMEI="" DEV_CHECKM8="" DEV_DFU=""
    DEV_BYPASS="(none)"
    DEV_STATUS="UNSUPPORTED"

    if [ "$DEVICE_MODE" = "dfu" ] && command -v lsusb >/dev/null 2>&1; then
        if read_dfu_serial_from_lsusb; then
            DEV_DFU="YES"
            msg_warn "Using DFU serial info from lsusb to avoid a pre-exploit libusb probe."
        fi
    fi

    if [ "$DEVICE_MODE" = "dfu" ] && [ -n "$DEV_CPID" ] && [ "$DEV_CPID" != "0x0000" ]; then
        case "${DEV_CPID#0x}" in
            8950|8955|8947|7002|8002|8960|7000|7001|8000|8003|8001|8010|8011|8012|8015)
                DEV_CHECKM8="YES"
                DEV_BYPASS="Path A (checkm8, A5-A11)"
                DEV_STATUS="SUPPORTED"
                ;;
            *)
                DEV_CHECKM8="NO"
                DEV_BYPASS="Path B (identity, A12+)"
                DEV_STATUS="SUPPORTED"
                ;;
        esac
        return 0
    fi

    output="$("$BINARY" --detect-only 2>&1)" || true

    if [ -z "$output" ]; then
        msg_err "Device query returned no output. The binary may have crashed or device disconnected."
        msg_info "Ensure the device is still connected. On Linux: check usbmuxd (sudo systemctl status usbmuxd)."
        msg_info "USB permission denied? Run with sudo, or: sudo cp 99-apple-dfu.rules /etc/udev/rules.d/ && sudo udevadm control --reload"
        return 0
    fi

    DEV_MODEL="$(echo "$output" | grep "Product Type:" | sed 's/.*Product Type:[[:space:]]*//')"
    DEV_CHIP_NAME="$(echo "$output" | grep "Chip Name:" | sed 's/.*Chip Name:[[:space:]]*//')"
    DEV_CPID="$(echo "$output" | grep "CPID:" | sed 's/.*CPID:[[:space:]]*//')"
    DEV_ECID="$(echo "$output" | grep "ECID:" | sed 's/.*ECID:[[:space:]]*//')"
    DEV_IOS="$(echo "$output" | grep "iOS Version:" | sed 's/.*iOS Version:[[:space:]]*//')"
    DEV_SERIAL="$(echo "$output" | grep "Serial:" | sed 's/.*Serial:[[:space:]]*//')"
    DEV_IMEI="$(echo "$output" | grep "IMEI:" | sed 's/.*IMEI:[[:space:]]*//')"
    DEV_CHECKM8="$(echo "$output" | grep "checkm8 vuln:" | sed 's/.*checkm8 vuln:[[:space:]]*//')"
    DEV_DFU="$(echo "$output" | grep "DFU Mode:" | sed 's/.*DFU Mode:[[:space:]]*//')"

    # Fallback: if libusb descriptor reads timed out, parse from lsusb.
    if [ "$DEVICE_MODE" = "dfu" ] &&
       { [ -z "$DEV_CPID" ] || [ "$DEV_CPID" = "0x0000" ]; } &&
       command -v lsusb >/dev/null 2>&1; then
        if read_dfu_serial_from_lsusb; then
            msg_warn "Using DFU serial fallback from lsusb (libusb descriptor reads timed out)."
        fi
    fi

    if [ "$DEV_CHECKM8" = "YES" ]; then
        DEV_BYPASS="Path A (checkm8, A5-A11)"
        DEV_STATUS="SUPPORTED"
    elif [ -n "$DEV_CPID" ] && [ "$DEV_CPID" != "0x0000" ]; then
        DEV_BYPASS="Path B (identity, A12+)"
        DEV_STATUS="SUPPORTED"
    else
        DEV_BYPASS="(none)"
        DEV_STATUS="UNSUPPORTED"
    fi
    return 0
}

# display_device_info -- Print a formatted device information table.
display_device_info() {
    echo ""
    echo "========================================"
    echo "  Device Information"
    echo "========================================"
    printf "  %-12s %s\n" "Model:"   "${DEV_MODEL:-(unknown)}"
    printf "  %-12s %s (CPID: %s)\n" "Chip:" "${DEV_CHIP_NAME:-(unknown)}" "${DEV_CPID:-(unknown)}"
    printf "  %-12s %s\n" "iOS:"     "${DEV_IOS:-(unknown)}"
    printf "  %-12s %s\n" "Serial:"  "${DEV_SERIAL:-(unknown)}"
    printf "  %-12s %s\n" "IMEI:"    "${DEV_IMEI:-(none / WiFi-only)}"
    printf "  %-12s %s\n" "Mode:"    "${DEVICE_MODE:-unknown}"
    printf "  %-12s %s\n" "Bypass:"  "$DEV_BYPASS"
    printf "  %-12s %s\n" "Status:"  "$DEV_STATUS"
    echo "========================================"
    echo ""
}
