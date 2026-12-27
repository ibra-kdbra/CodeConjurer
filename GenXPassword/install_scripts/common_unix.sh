# shellcheck shell=bash
#
# common_unix.sh
# Shared by install.sh (Arch) and install_debian.sh. Not meant to be run on its own.
#
# The including script defines install_package_for_svg QT_MAJOR_VERSION, the only thing that depends on the
# distribution, and then calls main "$@".
#
# Variables that can be set from outside:
#   BUILD_DIR  where the program was built (default: "build" in the project folder)
#   DESTDIR    put everything below this folder instead of / and skip the packages, for packaging and tests

set -euo pipefail

APP_NAME="GenXPassword"
PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build}"
DESTDIR="${DESTDIR:-}"

INSTALL_DIR="$DESTDIR/opt/GenXPassword"
LINK_DIR="$DESTDIR/usr/local/bin"
ICONS_DIR="$DESTDIR/usr/share/icons/hicolor"
DESKTOP_DIR="$DESTDIR/usr/share/applications"

usage() {
    echo "Usage: sudo $0 [install|uninstall]" >&2
    exit 2
}

fail() {
    echo "Error: $1" >&2
    exit 1
}

check_root() {
    if [ -z "$DESTDIR" ] && [ "$(id -u)" -ne 0 ]; then
        fail "This script must be run as root. Use sudo."
    fi
}

# The Qt libraries are there, otherwise the program could not have been built. The icons are SVG files though,
# and nothing complains when the plugin for them is missing: the buttons just stay empty.
install_dependencies() {
    if [ -n "$DESTDIR" ]; then
        return
    fi
    local qt
    qt="$(ldd "$BUILD_DIR/bin/$APP_NAME" | sed -n 's/^[[:space:]]*libQt\([0-9]*\)Widgets\.so.*/\1/p')"
    if [ -n "$qt" ]; then
        install_package_for_svg "$qt"
    fi
}

update_caches() {
    if [ -z "$DESTDIR" ]; then
        gtk-update-icon-cache -q "$ICONS_DIR" 2> /dev/null || true
        update-desktop-database -q "$DESKTOP_DIR" 2> /dev/null || true
    fi
}

install_app() {
    echo "Installing $APP_NAME..."

    install -D -m 755 "$BUILD_DIR/bin/$APP_NAME" "$INSTALL_DIR/bin/$APP_NAME"
    mkdir -p "$LINK_DIR"
    ln -sfn "/opt/GenXPassword/bin/$APP_NAME" "$LINK_DIR/$APP_NAME"

    # The command line program is only built by CMake.
    if [ -f "$BUILD_DIR/bin/genxpass" ]; then
        install -D -m 755 "$BUILD_DIR/bin/genxpass" "$INSTALL_DIR/bin/genxpass"
        ln -sfn "/opt/GenXPassword/bin/genxpass" "$LINK_DIR/genxpass"
    fi

    install -D -m 644 "$PROJECT_DIR/icons/genxpassword.svg" "$ICONS_DIR/scalable/apps/genxpassword.svg"
    install -D -m 644 "$PROJECT_DIR/icons/genxpassword.png" "$ICONS_DIR/512x512/apps/genxpassword.png"
    install -D -m 644 "$PROJECT_DIR/install_scripts/genxpassword.desktop" "$DESKTOP_DIR/genxpassword.desktop"
    remove_files_of_old_version
    update_caches

    echo "$APP_NAME installed successfully."
}

# The scripts of version 2.0.0 used another name for the desktop file, which would give two menu entries, and
# copied files that the program never read.
# "${NAME:?}" ends the script if the variable should ever be empty, instead of removing something else.
remove_files_of_old_version() {
    local old="$DESTDIR/usr/share/GenXPassword"
    rm -f "${DESKTOP_DIR:?}/GenXPassword.desktop" "${ICONS_DIR:?}/256x256/apps/genxpassword.png"
    rm -f "${old:?}"/translations/*.qm "${old:?}"/qss/*.css "${old:?}"/config/Settings.ini
    rmdir "$old/translations" "$old/qss" "$old/config" "$old" 2> /dev/null || true
    if [ -d "$old" ]; then
        echo "Left alone, holds files that this script has not installed: $old"
    fi
}

uninstall_app() {
    echo "Uninstalling $APP_NAME..."

    rm -f "${INSTALL_DIR:?}/bin/${APP_NAME:?}" "${INSTALL_DIR:?}/bin/genxpass"
    rm -f "${LINK_DIR:?}/${APP_NAME:?}" "${LINK_DIR:?}/genxpass"
    rm -f "${ICONS_DIR:?}/scalable/apps/genxpassword.svg" "${ICONS_DIR:?}/512x512/apps/genxpassword.png"
    rm -f "${DESKTOP_DIR:?}/genxpassword.desktop"
    rmdir "$INSTALL_DIR/bin" "$INSTALL_DIR" 2> /dev/null || true
    if [ -d "$INSTALL_DIR" ]; then
        echo "Left alone, holds files that this script has not installed: $INSTALL_DIR"
    fi
    remove_files_of_old_version
    update_caches

    echo "$APP_NAME uninstalled successfully. Settings in ~/.config/ibra-kdbra stay."
}

main() {
    if [ "$#" -gt 1 ]; then
        usage
    fi

    case "${1:-install}" in
        install)
            check_root
            # Before anything is changed.
            if [ ! -f "$BUILD_DIR/bin/$APP_NAME" ]; then
                fail "$BUILD_DIR/bin/$APP_NAME not found. Please build the project first."
            fi
            install_dependencies
            install_app
            ;;
        uninstall)
            check_root
            uninstall_app
            ;;
        *)
            usage
            ;;
    esac
}
