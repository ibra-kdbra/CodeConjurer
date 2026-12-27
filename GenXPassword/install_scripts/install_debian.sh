#!/bin/bash

# install_debian.sh
# Installation and Uninstallation script for GenXPassword on Debian-based systems
# Usage: sudo ./install_scripts/install_debian.sh [install|uninstall]

# shellcheck source=common_unix.sh
. "$(dirname "${BASH_SOURCE[0]}")/common_unix.sh"

install_package_for_svg() {
    local package="libqt$1svg$1"
    if [ "$(dpkg-query -W -f='${db:Status-Status}' "$package" 2> /dev/null || true)" = "installed" ]; then
        return
    fi
    # The package lists may be missing or too old, but refreshing them is not needed every time.
    apt-get install -y "$package" || { apt-get update && apt-get install -y "$package"; }
}

main "$@"
