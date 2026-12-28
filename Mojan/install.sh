#!/bin/sh
# Builds mojan and installs it for the current user, without root.
#
#   ./install.sh                 installs into ~/.local
#   ./install.sh --prefix DIR    installs into DIR
#   ./install.sh --uninstall     removes it again (with the same --prefix)
set -eu

prefix=${HOME:-}/.local
action=install

usage() {
    echo "usage: ./install.sh [--prefix DIR] [--uninstall]"
}

while [ $# -gt 0 ]; do
    case $1 in
        --prefix)
            if [ $# -lt 2 ] || [ -z "$2" ]; then
                echo "install.sh: --prefix: a directory is missing" >&2
                exit 2
            fi
            prefix=$2
            shift
            ;;
        --prefix=?*) prefix=${1#--prefix=} ;;
        --uninstall) action=uninstall ;;
        -h | --help)
            usage
            exit 0
            ;;
        *)
            echo "install.sh: $1: unknown option" >&2
            usage >&2
            exit 2
            ;;
    esac
    shift
done

case $prefix in
    /.local)
        echo "install.sh: HOME is not set; use --prefix DIR" >&2
        exit 1
        ;;
    /*) ;;
    *) prefix=$(pwd)/$prefix ;;
esac

cd "$(dirname "$0")"

if [ "$action" = uninstall ]; then
    make -s uninstall PREFIX="$prefix" DESTDIR=
    echo "mojan was removed from $prefix"
    exit 0
fi

# A directory of its own, so that a build in the source tree is not touched.
build=$(mktemp -d "${TMPDIR:-/tmp}/mojan-build.XXXXXX")
trap 'rm -rf "$build"' EXIT
trap 'exit 1' HUP INT TERM

make -s install PREFIX="$prefix" DESTDIR= BUILD="$build"
echo "mojan is installed as $prefix/bin/mojan"
case :${PATH:-}: in
    *":$prefix/bin:"*) ;;
    *)
        echo "$prefix/bin is not in PATH. To change that, add this line to ~/.profile:"
        echo "    PATH=\"$prefix/bin:\$PATH\""
        ;;
esac
