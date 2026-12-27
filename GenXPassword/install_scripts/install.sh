#!/bin/bash

# install.sh
# Installation and Uninstallation script for GenXPassword on Arch Linux
# Usage: sudo ./install_scripts/install.sh [install|uninstall]

# shellcheck source=common_unix.sh
. "$(dirname "${BASH_SOURCE[0]}")/common_unix.sh"

install_package_for_svg() {
    pacman -S --needed --noconfirm "qt$1-svg"
}

main "$@"
