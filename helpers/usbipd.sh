#!/bin/bash
# helpers/usbipd.sh -- WSL usbipd auto-attach management.
#
# Sourced by start.sh.  Depends on: msg_ok/msg_info/msg_warn
# (from os_detect.sh), DETECTED_OS.

# ------------------------------------------------------------------ #
# usbipd auto-attach (WSL only)                                       #
# ------------------------------------------------------------------ #

# PowerShell snippet to resolve usbipd.exe -- tries PATH first, then
# falls back to the default install location.  Injected into every
# powershell.exe -Command invocation that needs usbipd.
# shellcheck disable=SC2016
_PS_RESOLVE_USBIPD='$usbipd = if (Get-Command usbipd -ErrorAction SilentlyContinue) { "usbipd" } else { Join-Path $env:ProgramFiles "usbipd-win\usbipd.exe" }; '

# start_usbipd_auto_attach -- Launch usbipd auto-attach in background.
# On WSL, the checkm8 exploit intentionally resets the USB bus; usbipd
# drops the attachment on every disconnect.  Auto-attach with
# --hardware-id 05ac:1227 (Apple DFU VID:PID) keeps the device visible
# across resets without knowing the bus ID.
# Sets:    USBIPD_AUTOATTACH_PID (Windows PID, or "" on failure)
# Returns: 0 always (failure is non-fatal)
start_usbipd_auto_attach() {
    USBIPD_AUTOATTACH_PID=""
    if [ "$DETECTED_OS" != "wsl" ]; then
        return 0
    fi
    if ! command -v powershell.exe >/dev/null 2>&1; then
        return 0
    fi
    msg_info "Setting up automatic USB reconnection (this keeps your phone connected during the process)..."
    USBIPD_AUTOATTACH_PID=$(
        powershell.exe -NoProfile -Command \
            "${_PS_RESOLVE_USBIPD}"'Start-Process -FilePath $usbipd -ArgumentList "attach","--hardware-id","05ac:1227","--wsl","--auto-attach" -WindowStyle Hidden -PassThru | Select-Object -ExpandProperty Id' \
            2>/dev/null | tr -d '\r\n'
    ) || USBIPD_AUTOATTACH_PID=""
    if [ -n "$USBIPD_AUTOATTACH_PID" ]; then
        msg_ok "Automatic USB reconnection is active."
    else
        msg_warn "Could not set up automatic USB reconnection.\n  If your phone disconnects during the process, you may need to reconnect it manually.\n  To install the USB sharing tool, run in Windows PowerShell: winget install usbipd"
    fi
}

# stop_usbipd_auto_attach -- Kill the background usbipd auto-attach process.
# Uses: USBIPD_AUTOATTACH_PID
stop_usbipd_auto_attach() {
    if [ -z "${USBIPD_AUTOATTACH_PID:-}" ]; then
        return 0
    fi
    powershell.exe -NoProfile -Command \
        "Stop-Process -Id $USBIPD_AUTOATTACH_PID -Force -ErrorAction SilentlyContinue" \
        2>/dev/null || true
    USBIPD_AUTOATTACH_PID=""
}
