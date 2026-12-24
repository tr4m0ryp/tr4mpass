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
        msg_err "Homebrew is not installed. Install: /bin/bash -c \"\$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)\""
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
        msg_warn "pkg-config not found, installing it first..."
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

    msg_warn "Missing: ${MISSING_DEPS[*]}"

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
        msg_err "Still missing after install: ${MISSING_DEPS[*]}"
        msg_info "Manual install per library (Debian/Ubuntu shown; adapt for your distro):"
        for dep in "${MISSING_DEPS[@]}"; do
            case "$dep" in
                libusb-1.0)             msg_info "  libusb: sudo apt install libusb-1.0-0-dev" ;;
                libplist-2.0)           msg_info "  libplist: sudo apt install libplist-dev" ;;
                libimobiledevice-1.0)   msg_info "  libimobiledevice: sudo apt install libimobiledevice-dev" ;;
                libirecovery-1.0)       msg_info "  libirecovery: sudo apt install libirecovery-1.0-dev (may need PPA: sudo add-apt-repository ppa:nickvision-team/ppa)" ;;
                libssh2)                msg_info "  libssh2: sudo apt install libssh2-1-dev (required for Phase 2C SSH delivery)" ;;
                libcurl)                msg_info "  libcurl: sudo apt install libcurl4-openssl-dev (required for Albert activation calls)" ;;
                openssl)                msg_info "  openssl: sudo apt install libssl-dev" ;;
                *)                      msg_info "  $dep: check your distro's package search" ;;
            esac
        done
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
        msg_err "Expected binary at $BINARY but found a directory. Fix: rm -rf '$BINARY' && make clean && make"
        exit 1
    fi

    msg_info "Building tr4mpass..."
    if ! (cd "$SCRIPT_DIR" && make clean && make); then
        msg_err "Build failed. Common causes and fixes:"
        msg_info "  'libusb.h not found' -> sudo apt install libusb-1.0-0-dev (Debian/Ubuntu) or brew install libusb (macOS)"
        msg_info "  'library not found for -lssh2' -> sudo apt install libssh2-1-dev (Debian) or brew install libssh2 (macOS)"
        msg_info "  'plist/plist.h not found' -> sudo apt install libplist-dev (Debian) or brew install libplist (macOS)"
        msg_info "  macOS arm64 linker errors -> ensure /opt/homebrew/lib is in LIBRARY_PATH"
        exit 1
    fi

    if [ ! -f "$BINARY" ]; then
        msg_err "Build completed but binary not found at $BINARY."
        exit 1
    fi

    if [ ! -x "$BINARY" ]; then
        msg_err "Binary exists but is not executable. Run: chmod +x $BINARY"
        exit 1
    fi

    msg_ok "Build successful."
}
