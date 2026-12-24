#!/bin/bash
# helpers/deps.sh -- Dependency checking, installation, and build.
#
# Sourced by start.sh.  Depends on: msg_ok/msg_err/msg_info/msg_warn
# (from os_detect.sh), DETECTED_OS, PKGCONFIG_DEPS, detect_linux_pm,
# BINARY, SCRIPT_DIR.

# ------------------------------------------------------------------ #
# Dependency checking                                                  #
# ------------------------------------------------------------------ #

# check_missing_deps -- Scan PKGCONFIG_DEPS for unresolved libraries.
# Sets: MISSING_DEPS (array of pkg-config names not found on the system)
check_missing_deps() {
    MISSING_DEPS=()
    for dep in "${PKGCONFIG_DEPS[@]}"; do
        if ! pkg-config --exists "$dep" 2>/dev/null; then
            MISSING_DEPS+=("$dep")
        fi
    done
}

# ------------------------------------------------------------------ #
# Per-platform installers                                              #
# ------------------------------------------------------------------ #

# install_deps_macos -- Install all project dependencies via Homebrew.
# Exits: 1 if Homebrew is not installed
install_deps_macos() {
    if ! command -v brew >/dev/null 2>&1; then
        msg_err "Homebrew (a tool that installs software on Mac) is not installed."
        msg_info "To install it, open Terminal and paste this command:"
        msg_info "  /bin/bash -c \"\$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)\""
        msg_info "Then run this tool again."
        exit 1
    fi

    local brew_pkgs="libimobiledevice libirecovery libusb libplist openssl curl pkg-config libssh2"
    msg_info "Installing dependencies via Homebrew..."
    brew install $brew_pkgs
    msg_ok "Homebrew dependencies installed."
}

# macos_prep_pkgconfig -- Add Homebrew keg-only prefixes to PKG_CONFIG_PATH.
# openssl and curl are keg-only; their .pc files are not on the default
# search path without this.
macos_prep_pkgconfig() {
    if ! command -v brew >/dev/null 2>&1; then
        return 0
    fi
    local ossl_prefix curl_prefix extra=""
    ossl_prefix="$(brew --prefix openssl 2>/dev/null || true)"
    curl_prefix="$(brew --prefix curl 2>/dev/null || true)"
    [ -n "$ossl_prefix" ] && extra="${ossl_prefix}/lib/pkgconfig"
    [ -n "$curl_prefix" ] && extra="${extra:+${extra}:}${curl_prefix}/lib/pkgconfig"
    if [ -n "$extra" ]; then
        export PKG_CONFIG_PATH="${extra}${PKG_CONFIG_PATH:+:${PKG_CONFIG_PATH}}"
    fi
}

# install_deps_linux_apt -- Install project dependencies via apt-get.
# Handles variant package names for libirecovery and libcurl.
install_deps_linux_apt() {
    local irecovery_pkg curl_dev_pkg apt_pkgs

    if apt-cache show libirecovery-1.0-dev >/dev/null 2>&1; then
        irecovery_pkg="libirecovery-1.0-dev"
    elif apt-cache show libirecovery-dev >/dev/null 2>&1; then
        irecovery_pkg="libirecovery-dev"
    else
        irecovery_pkg="libirecovery-1.0-dev"
    fi

    if apt-cache show libcurl4-openssl-dev >/dev/null 2>&1; then
        curl_dev_pkg="libcurl4-openssl-dev"
    elif apt-cache show libcurl4-gnutls-dev >/dev/null 2>&1; then
        curl_dev_pkg="libcurl4-gnutls-dev"
    else
        curl_dev_pkg="libcurl4-openssl-dev"
    fi

    apt_pkgs="libimobiledevice-dev $irecovery_pkg libusb-1.0-0-dev libplist-dev libssl-dev $curl_dev_pkg libssh2-1-dev pkg-config build-essential usbutils usbmuxd"
    msg_info "Installing dependencies via apt..."
    sudo apt-get update -qq
    sudo apt-get install -y $apt_pkgs
    msg_ok "APT dependencies installed."
}

# install_deps_linux_dnf -- Install project dependencies via dnf.
install_deps_linux_dnf() {
    local dnf_pkgs="libimobiledevice-devel libirecovery-devel libusb1-devel libplist-devel openssl-devel libcurl-devel libssh2-devel pkg-config gcc make"
    msg_info "Installing dependencies via dnf..."
    sudo dnf install -y $dnf_pkgs
    msg_ok "DNF dependencies installed."
}

# install_deps_linux_pacman -- Install project dependencies via pacman.
install_deps_linux_pacman() {
    local pacman_pkgs="libimobiledevice libirecovery libusb libplist openssl libssh2 curl pkgconf base-devel"
    msg_info "Installing dependencies via pacman..."
    sudo pacman -S --needed --noconfirm $pacman_pkgs
    msg_ok "pacman dependencies installed."
}

# install_deps_linux_zypper -- Install project dependencies via zypper.
install_deps_linux_zypper() {
    local zypper_pkgs="libimobiledevice-devel libirecovery-devel libusb-1_0-devel libplist-2_0-devel openssl-devel libssh2-devel libcurl-devel pkg-config gcc make"
    msg_info "Installing dependencies via zypper..."
    sudo zypper install -y $zypper_pkgs
    msg_ok "zypper dependencies installed."
}

# install_deps_linux_apk -- Install project dependencies via apk (Alpine).
install_deps_linux_apk() {
    local apk_pkgs="libimobiledevice-dev libirecovery-dev libusb-dev libplist-dev openssl-dev libssh2-dev curl-dev pkgconfig gcc make musl-dev"
    msg_info "Installing dependencies via apk..."
    sudo apk add --no-cache $apk_pkgs
    msg_ok "apk dependencies installed."
}

# install_deps -- Orchestrate dependency detection and installation.
# Installs pkg-config first if missing, then checks PKGCONFIG_DEPS
# and delegates to the per-platform installer.  Prints per-library
# manual install commands when auto-install fails.
# Uses:  DETECTED_OS, PKGCONFIG_DEPS
# Exits: 1 if dependencies cannot be resolved after installation
install_deps() {
    if [ "$DETECTED_OS" = "macos" ]; then
        macos_prep_pkgconfig
    fi

    if ! command -v pkg-config >/dev/null 2>&1; then
        msg_warn "Some build tools are missing. Installing them now..."
        case "$DETECTED_OS" in
            macos) brew install pkg-config ;;
            linux|wsl)
                detect_linux_pm
                case "$LINUX_PM" in
                    apt)    sudo apt-get update -qq && sudo apt-get install -y pkg-config ;;
                    dnf)    sudo dnf install -y pkg-config ;;
                    pacman) sudo pacman -S --needed --noconfirm pkgconf ;;
                    zypper) sudo zypper install -y pkg-config ;;
                    apk)    sudo apk add --no-cache pkgconfig ;;
                esac
                ;;
        esac
    fi

    check_missing_deps

    if [ ${#MISSING_DEPS[@]} -eq 0 ]; then
        msg_ok "All dependencies are already installed."
        return 0
    fi

    msg_warn "Some required software is missing. Installing it now..."

    case "$DETECTED_OS" in
        macos)
            install_deps_macos
            macos_prep_pkgconfig
            ;;
        linux|wsl)
            detect_linux_pm
            case "$LINUX_PM" in
                apt)    install_deps_linux_apt ;;
                dnf)    install_deps_linux_dnf ;;
                pacman) install_deps_linux_pacman ;;
                zypper) install_deps_linux_zypper ;;
                apk)    install_deps_linux_apk ;;
            esac
            ;;
    esac

    check_missing_deps
    if [ ${#MISSING_DEPS[@]} -gt 0 ]; then
        msg_err "Some required software could not be installed automatically."
        msg_info "You can try installing them yourself. Copy and paste each line below:"
        for dep in "${MISSING_DEPS[@]}"; do
            case "$dep" in
                libusb-1.0)             msg_info "  USB software:        sudo apt install libusb-1.0-0-dev" ;;
                libplist-2.0)           msg_info "  Apple file support:  sudo apt install libplist-dev" ;;
                libimobiledevice-1.0)   msg_info "  iPhone connection:   sudo apt install libimobiledevice-dev" ;;
                libirecovery-1.0)       msg_info "  Recovery mode tools: sudo apt install libirecovery-1.0-dev" ;;
                libssh2)                msg_info "  Secure connection:   sudo apt install libssh2-1-dev" ;;
                libcurl)                msg_info "  Network downloads:   sudo apt install libcurl4-openssl-dev" ;;
                openssl)                msg_info "  Encryption support:  sudo apt install libssl-dev" ;;
                *)                      msg_info "  $dep: search your system's package manager for this name" ;;
            esac
        done
        msg_info "If you are not on Ubuntu/Debian, search your system's app store for these names."
        exit 1
    fi

    msg_ok "All dependencies verified."
}

# ------------------------------------------------------------------ #
# Build                                                               #
# ------------------------------------------------------------------ #

# build_project -- Compile the tr4mpass binary via make.
# Uses:  BINARY, SCRIPT_DIR
# Exits: 1 if build fails or binary is not produced
build_project() {
    if [ -f "$BINARY" ] && [ -x "$BINARY" ]; then
        msg_ok "Binary already built: $BINARY"
        return 0
    fi

    if [ -d "$BINARY" ]; then
        msg_err "Something went wrong with a previous build attempt."
        msg_info "To fix this, run these commands:"
        msg_info "  Step 1: rm -rf '$BINARY'"
        msg_info "  Step 2: make clean && make"
        exit 1
    fi

    msg_info "Building tr4mpass..."
    if ! (cd "$SCRIPT_DIR" && make clean && make); then
        msg_err "The build did not complete. Some required software may be missing."
        msg_info "Try installing these, then run the tool again:"
        msg_info "  On Ubuntu/Debian:"
        msg_info "    sudo apt install libusb-1.0-0-dev libssh2-1-dev libplist-dev"
        msg_info "  On macOS:"
        msg_info "    brew install libusb libssh2 libplist"
        exit 1
    fi

    if [ ! -f "$BINARY" ]; then
        msg_err "The build seemed to finish, but the program file was not created."
        msg_info "Try running 'make clean && make' and check for error messages."
        exit 1
    fi

    if [ ! -x "$BINARY" ]; then
        msg_err "The program was built but cannot be run yet."
        msg_info "To fix this, type: chmod +x $BINARY"
        exit 1
    fi

    msg_ok "Build successful."
}
