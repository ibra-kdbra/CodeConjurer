#!/bin/sh
# Builds and tests everything in several ways, for people who change the source: GCC and Clang
# with and without optimisation and with warnings as errors, sanitizers, the same results from
# every build, and the installed programs and library.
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
work=$(CDPATH='' cd -- "$work" && pwd)

# build NAME COMPILER TARGET CMAKE_ARGUMENTS...
build() {
    name=$1
    compiler=$2
    target=$3
    shift 3
    if ! command -v "$compiler" >/dev/null; then
        echo "== $name: skipped, there is no $compiler"
        return 1
    fi
    echo "== $name"
    cmake -S "$source" -B "$work/$name" -DCMAKE_CXX_COMPILER="$compiler" -DCMAKE_CXX_FLAGS=-Werror "$@" >"$work/$name.log"
    cmake --build "$work/$name" -j "$jobs" --target "$target" >>"$work/$name.log" 2>&1 || {
        tail -n 40 "$work/$name.log"
        exit 1
    }
}

# results NAME: everything that the programs make of the examples, and the checksum over
# the results for thousands of random files
results() {
    bin="$work/$1"
    out="$work/$1.results"
    rm -rf "$out"
    mkdir -p "$out/sbi"
    (
        cd "$out"
        for kind in bnk ibk pc98 csv; do "$bin/fmdemo" $kind demo.$kind; done
        for mode in 1 2 3 4 5 6 7; do
            "$bin/bnk2mml" demo.bnk bnk-$mode.txt $mode
            "$bin/ibk2mml" demo.ibk ibk-$mode.txt $mode
        done
        "$bin/bnk2opl" demo.bnk bnk.op3
        "$bin/ibk2opl" demo.ibk ibk.h --header
        "$bin/bnk2sbi" demo.bnk sbi --by-name
        "$bin/csvtowjini" demo.csv -o list.ini
        "$bin/opndumper" demo.pc98 --opm demo.opm --fmmidi demo.txt
        "$bin/opndumper" demo.pc98 --list
        "$bin/tests/damaged_files"
    ) >"$out.txt" 2>&1
    mv "$out.txt" "$out/messages.txt"
    if [ "$1" != gcc ]; then diff -r "$work/gcc.results" "$out" && echo "the same results as gcc"; fi
}

check() {
    build "$1" "$2" all "$3" "$4" || return 0
    ctest --test-dir "$work/$1" --output-on-failure
    results "$1"
}

check gcc g++ -DCMAKE_BUILD_TYPE=Release -DSANITIZE=
check gcc-debug g++ -DCMAKE_BUILD_TYPE=Debug -DSANITIZE=
check clang clang++ -DCMAKE_BUILD_TYPE=Release -DSANITIZE=
check clang-debug clang++ -DCMAKE_BUILD_TYPE=Debug -DSANITIZE=
check clang-sanitizers clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSANITIZE=address,undefined

# A program with a newer standard can contain the project as well.
build gcc-c++20 g++ fmdemo -DCMAKE_CXX_STANDARD=20 -DBUILD_TESTING=OFF || true

# MemorySanitizer reports wrong errors for the strings that come compiled with libstdc++. Its
# headers use those for C++17, but not for C++20.
if build clang-memory clang++ damaged_files -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSANITIZE=memory -DCMAKE_CXX_STANDARD=20; then
    "$work/clang-memory/tests/damaged_files"
fi

echo "== installed programs and library"
rm -rf "$work/root" "$work/consumer"
cmake --install "$work/gcc" --prefix "$work/root" >/dev/null
bin="$work/root/bin"
cmake -S "$source/tests/consumer" -B "$work/consumer" -DCMAKE_PREFIX_PATH="$work/root" >/dev/null
cmake --build "$work/consumer" >/dev/null
"$bin/fmdemo" bnk "$work/demo.bnk"
test "$("$work/consumer/levels" "$work/demo.bnk" | head -n 1)" = "DEMO is 0 dB below the maximum"
for tool in bnk2mml bnk2opl bnk2sbi ibk2mml ibk2opl ibk2sbi csvtowjini opndumper fmdemo; do "$bin/$tool" --help >/dev/null; done
echo "everything is good"
