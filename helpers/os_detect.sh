#!/bin/bash
# helpers/os_detect.sh -- Logging utilities and OS/platform detection.
#
# Sourced by start.sh.  Depends on ANSI colour variables (RED, GREEN,
# YELLOW, CYAN, BOLD, RESET) being set before this file is loaded.

# ------------------------------------------------------------------ #
# Logging helpers                                                     #
# ------------------------------------------------------------------ #

# msg_ok <text> -- Print a green [+] success message to stdout.
msg_ok()   { printf "${GREEN}[+]${RESET} %s\n" "$1"; }

# msg_err <text> -- Print a red [-] error message to stdout.
msg_err()  { printf "${RED}[-]${RESET} %s\n" "$1"; }

# msg_info <text> -- Print a cyan [*] informational message to stdout.
msg_info() { printf "${CYAN}[*]${RESET} %s\n" "$1"; }

# msg_warn <text> -- Print a yellow [!] warning message to stdout.
msg_warn() { printf "${YELLOW}[!]${RESET} %s\n" "$1"; }

# print_banner -- Display the tr4mpass version header.
print_banner() {
    printf "${BOLD}"
    echo "========================================"
    echo "  tr4mpass v0.2.0"
    echo "  Activation lock bypass research tool"
    echo "========================================"
    printf "${RESET}\n"
}

# ------------------------------------------------------------------ #
# OS detection                                                        #
# ------------------------------------------------------------------ #

# detect_os -- Identify the host platform and package ecosystem.
# Sets:  DETECTED_OS  ("macos" | "linux" | "wsl")
# Exits: 1 on unsupported platforms (native Windows, unknown kernel)
detect_os() {
    local kernel
    kernel="$(uname -s)"

    case "$kernel" in
        Darwin)
            DETECTED_OS="macos"
            msg_ok "Detected OS: macOS ($(sw_vers -productVersion 2>/dev/null || echo 'unknown version'))"
            ;;
        Linux)
            if [ -n "${WSL_DISTRO_NAME:-}" ] || grep -qi microsoft /proc/version 2>/dev/null; then
                DETECTED_OS="wsl"
                msg_ok "Detected OS: Linux (WSL -- ${WSL_DISTRO_NAME:-unknown})"
            else
                DETECTED_OS="linux"
                msg_ok "Detected OS: Linux ($(. /etc/os-release 2>/dev/null && echo "$PRETTY_NAME" || echo 'unknown distro'))"
            fi
            ;;
        MINGW*|MSYS*|CYGWIN*)
            msg_err "This tool does not run on Windows directly."
            msg_info "To use it on Windows, you need WSL (Windows Subsystem for Linux)."
            msg_info "  Step 1: Open PowerShell as Administrator"
            msg_info "  Step 2: Type: wsl --install"
            msg_info "  Step 3: Restart your computer, then try again from inside WSL"
            exit 1
            ;;
        *)
            if [ -n "${MSYSTEM:-}" ]; then
                msg_err "This tool does not run in Git Bash or MSYS2."
                msg_info "To use it on Windows, you need WSL (Windows Subsystem for Linux)."
                msg_info "  Step 1: Open PowerShell as Administrator"
                msg_info "  Step 2: Type: wsl --install"
                msg_info "  Step 3: Restart your computer, then try again from inside WSL"
                exit 1
            fi
            msg_err "Your system ($kernel) is not supported."
            msg_info "This tool only works on macOS or Linux."
            exit 1
            ;;
    esac
}

# preflight_wsl_path -- Refuse to run from a Windows-mounted path.
# On WSL the 9p /mnt/<drive> mount breaks USB passthrough performance
# and corrupts timing-sensitive DFU transfers.  Must be called after
# detect_os sets DETECTED_OS.
# Uses:  DETECTED_OS, SCRIPT_DIR (from start.sh)
preflight_wsl_path() {
    if [ "$DETECTED_OS" != "wsl" ]; then
        return 0
    fi

    case "${SCRIPT_DIR:-}" in
        /mnt/[a-zA-Z]/*)
            msg_err "This repo is checked out on a Windows-mounted path: $SCRIPT_DIR"
            msg_info "WSL's /mnt/<drive> filesystem breaks USB passthrough performance and can"
            msg_info "corrupt timing-sensitive DFU transfers. Clone into your Linux home instead:"
            msg_info "  cd ~ && git clone <this-repo-url> tr4mpass && cd tr4mpass && ./start.sh"
            exit 1
            ;;
    esac
}

# detect_linux_pm -- Identify the system's package manager.
# Sets:  LINUX_PM  ("apt" | "dnf" | "pacman" | "zypper" | "apk")
# Exits: 1 if no supported package manager is found
detect_linux_pm() {
    if command -v apt-get >/dev/null 2>&1; then
        LINUX_PM="apt"
    elif command -v dnf >/dev/null 2>&1; then
        LINUX_PM="dnf"
    elif command -v pacman >/dev/null 2>&1; then
        LINUX_PM="pacman"
    elif command -v zypper >/dev/null 2>&1; then
        LINUX_PM="zypper"
    elif command -v apk >/dev/null 2>&1; then
        LINUX_PM="apk"
    else
        msg_err "Could not find a way to install software on your system automatically."
        msg_info "You may need to install the required libraries yourself."
        msg_info "Search your system's app store or package manager for:"
        msg_info "  libusb, libimobiledevice, libirecovery"
        exit 1
    fi
}
