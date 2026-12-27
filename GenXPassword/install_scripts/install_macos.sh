#!/bin/bash

# install_macos.sh
# Installation and Uninstallation script for GenXPassword on macOS
# Usage: ./install_scripts/install_macos.sh [install|uninstall]
#
# Variables that can be set from outside:
#   BUILD_DIR         where the program was built (default: "build" in the project folder)
#   APPLICATIONS_DIR  where to put GenXPassword.app (default: /Applications)

set -euo pipefail

APP_NAME="GenXPassword"
PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build}"
APPLICATIONS_DIR="${APPLICATIONS_DIR:-/Applications}"
VERSION="$(sed -n 's/^#define GENX_VERSION "\(.*\)"$/\1/p' "$PROJECT_DIR/core/version.h")"

usage() {
    echo "Usage: $0 [install|uninstall]" >&2
    exit 2
}

fail() {
    echo "Error: $1" >&2
    exit 1
}

# Administrators may write to /Applications without root rights.
check_rights() {
    if [ ! -w "$APPLICATIONS_DIR" ]; then
        fail "$APPLICATIONS_DIR is not writable. Use sudo, or set APPLICATIONS_DIR to a folder of your own."
    fi
}

# macdeployqt leaves out the translations of Qt itself. $1: folder to put them in
copy_qt_translations() {
    local qmake source language
    qmake="$(command -v qmake6 || command -v qmake || true)"
    source="$([ -z "$qmake" ] || "$qmake" -query QT_INSTALL_TRANSLATIONS)"
    mkdir -p "$1"
    for language in es fr ja ar; do
        if [ -f "$source/qtbase_$language.qm" ]; then
            cp "$source/qtbase_$language.qm" "$1/"
        fi
    done
}

# Makes a bundle around the program found in the build folder. $1: folder to put it in
create_app_bundle() {
    local bundle="$1/GenXPassword.app" executable
    # qmake and CMake build a bundle on macOS. Only the program is taken from it.
    executable="$BUILD_DIR/bin/$APP_NAME.app/Contents/MacOS/$APP_NAME"
    if [ ! -f "$executable" ]; then
        executable="$BUILD_DIR/bin/$APP_NAME"
    fi
    if [ ! -f "$executable" ]; then
        fail "$APP_NAME not found in $BUILD_DIR/bin. Please build the project first."
    fi

    mkdir -p "$bundle/Contents/MacOS" "$bundle/Contents/Resources"
    cp "$executable" "$bundle/Contents/MacOS/$APP_NAME"
    chmod 755 "$bundle/Contents/MacOS/$APP_NAME"

    local iconset="$1/genxpassword.iconset" size
    mkdir "$iconset"
    for size in 16 32 128 256; do
        sips -z "$size" "$size" "$PROJECT_DIR/icons/genxpassword.png" \
            --out "$iconset/icon_${size}x${size}.png" > /dev/null
        sips -z "$((size * 2))" "$((size * 2))" "$PROJECT_DIR/icons/genxpassword.png" \
            --out "$iconset/icon_${size}x${size}@2x.png" > /dev/null
    done
    cp "$PROJECT_DIR/icons/genxpassword.png" "$iconset/icon_512x512.png"
    iconutil -c icns "$iconset" -o "$bundle/Contents/Resources/genxpassword.icns"

    cat <<EOL > "$bundle/Contents/Info.plist"
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key>
    <string>$APP_NAME</string>
    <key>CFBundleDisplayName</key>
    <string>$APP_NAME</string>
    <key>CFBundleIdentifier</key>
    <string>io.github.ibra-kdbra.$APP_NAME</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>CFBundleShortVersionString</key>
    <string>$VERSION</string>
    <key>CFBundleVersion</key>
    <string>$VERSION</string>
    <key>CFBundleExecutable</key>
    <string>$APP_NAME</string>
    <key>CFBundleIconFile</key>
    <string>genxpassword.icns</string>
    <key>NSHighResolutionCapable</key>
    <true/>
</dict>
</plist>
EOL

    # Copies Qt into the bundle, so that it goes on working when Qt is updated or removed.
    if command -v macdeployqt > /dev/null; then
        macdeployqt "$bundle"
        copy_qt_translations "$bundle/Contents/Resources/translations"
        # The changed libraries need a new signature, Apple silicon refuses to run them otherwise.
        codesign --force --deep --sign - "$bundle"
    else
        echo "macdeployqt not found, $APP_NAME will need the Qt it was built with."
    fi
}

# "${NAME:?}" ends the script if the variable should ever be empty, instead of removing something else.
remove_app() {
    rm -rf "${APPLICATIONS_DIR:?}/GenXPassword.app"
}

install_app() {
    echo "Installing $APP_NAME to $APPLICATIONS_DIR..."
    WORK_DIR="$(mktemp -d)"
    trap 'rm -rf "${WORK_DIR:?}"' EXIT
    create_app_bundle "$WORK_DIR"
    # An existing installation is only replaced once the new one is complete.
    remove_app
    mv "$WORK_DIR/GenXPassword.app" "$APPLICATIONS_DIR/"
    echo "$APP_NAME installed successfully."
}

uninstall_app() {
    echo "Uninstalling $APP_NAME..."
    remove_app
    echo "$APP_NAME uninstalled successfully. Settings in ~/Library/Preferences/ibra-kdbra stay."
}

if [ "$#" -gt 1 ]; then
    usage
fi

case "${1:-install}" in
    install)
        check_rights
        install_app
        ;;
    uninstall)
        check_rights
        uninstall_app
        ;;
    *)
        usage
        ;;
esac
