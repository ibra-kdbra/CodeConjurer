#!/bin/sh
# Builds and tests everything in several ways, for people who change the source:
# GCC and Clang with warnings as errors, sanitizers, each version of Qt that is there,
# and the installed programs without the build tree.
#
# Usage: tests/check_all.sh [WORK_DIRECTORY [JOBS]]
# The directory is created if it is missing; without one a temporary directory is used.
set -eu

source=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
work=${1:-}
jobs=${2:-2}
if [ -z "$work" ]; then
    work=$(mktemp -d)
    trap 'rm -rf "$work"' EXIT
fi
mkdir -p "$work"

# check NAME COMPILER CMAKE_ARGUMENTS...
check() {
    name=$1
    compiler=$2
    shift 2
    if ! command -v "$compiler" >/dev/null; then
        echo "== $name: skipped, there is no $compiler"
        return
    fi
    echo "== $name"
    cmake -S "$source" -B "$work/$name" -DCMAKE_CXX_COMPILER="$compiler" -DCMAKE_CXX_FLAGS=-Werror "$@" >"$work/$name.log"
    cmake --build "$work/$name" -j "$jobs" >>"$work/$name.log" 2>&1 || {
        tail -n 40 "$work/$name.log"
        exit 1
    }
    ctest --test-dir "$work/$name" --output-on-failure
}

# Qt and fontconfig keep some memory until the end; only leaks of this program count.
printf 'leak:libfontconfig\nleak:libQt\nleak:libglib\n' >"$work/leaks.txt"
export LSAN_OPTIONS="suppressions=$work/leaks.txt:print_suppressions=0"

check gcc g++ -DCMAKE_BUILD_TYPE=Release
check clang clang++ -DCMAKE_BUILD_TYPE=Release
check clang-sanitizers clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSANITIZE=address,undefined
check gcc-qt5 g++ -DCMAKE_BUILD_TYPE=Release -DQT_MAJOR=5
check gcc-no-window g++ -DCMAKE_BUILD_TYPE=Release -DBUILD_WINDOWS=OFF

# Without an installed GoogleTest it is downloaded. Here its source, if the system has it, takes the
# place of the download, so this needs no network.
googletest=/usr/src/googletest
if [ -d "$googletest" ]; then
    echo "== configuration without an installed GoogleTest"
    cmake -S "$source" -B "$work/own-googletest" -DCMAKE_DISABLE_FIND_PACKAGE_GTest=ON \
        -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST="$googletest" >"$work/own-googletest.log"
fi

echo "== installed programs"
rm -rf "$work/root"
DESTDIR="$work/root" cmake --install "$work/gcc" --prefix /opt/algo >/dev/null
bin="$work/root/opt/algo/bin"
cd /
test "$("$bin/algo" example change | "$bin/algo" change -q)" = "$("$work/gcc/algo" example change | "$work/gcc/algo" change -q)"
"$bin/algo" help dijkstra >/dev/null
for file in share/man/man1/algo.1 share/bash-completion/completions/algo; do test -s "$work/root/opt/algo/$file"; done
if [ -x "$bin/algoview" ]; then
    "$bin/algoview" --page heap --example --screenshot "$work/heap.png"
    test -s "$work/heap.png"
    for file in share/man/man1/algoview.1 share/applications/algoview.desktop share/icons/hicolor/scalable/apps/algoview.svg; do
        test -s "$work/root/opt/algo/$file"
    done
fi
echo "everything is good"
