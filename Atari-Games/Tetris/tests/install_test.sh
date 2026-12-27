#!/bin/sh
# Installs with make into an empty directory, plays the installed program from another place, installs once more
# and uninstalls. A list of results that is there must stay as it is.
# usage: install_test.sh MAKE SOURCE
set -eu
make=$1
source=$(cd "$2" && pwd)
place=$(mktemp -d)
trap 'rm -rf "$place"' EXIT INT TERM

fail() {
    echo "install_test: $*" >&2
    exit 1
}

do_make() {
    # The variables of an outer make must not change what is tested here.
    env -u MAKEFLAGS -u MFLAGS "$make" -C "$source" OUT="$place/out" "$@" >"$place/log" 2>&1 || {
        cat "$place/log" >&2
        fail "make $* failed"
    }
}

do_make
do_make install DESTDIR="$place/root"
test -x "$place/root/usr/local/bin/tetris" || fail "the default prefix is not /usr/local"
test -f "$place/root/usr/local/share/man/man6/tetris.6" || fail "the manual page is missing"
do_make install PREFIX="$place/home dir/.local"
program="$place/home dir/.local/bin/tetris"

mkdir -p "$place/data/tetris"
printf 'tetris results 1\n324\t2\t1\t2026-12-27T10:00:00Z\tmira\n' >"$place/data/tetris/scores"
cp -p "$place/data/tetris/scores" "$place/before"
cd /
XDG_DATA_HOME="$place/data" "$program" --show-scores | grep -q 'mira' || fail "the installed program does not work"
"$program" --seed 1 --simulate ' ' | grep -q '^points' || fail "--simulate does not work after installation"

do_make install PREFIX="$place/home dir/.local"
do_make uninstall PREFIX="$place/home dir/.local"
do_make uninstall DESTDIR="$place/root"
test ! -e "$program" || fail "uninstall left the program"
test -z "$(find "$place/root" "$place/home dir" -type f)" || fail "uninstall left files"
cmp "$place/before" "$place/data/tetris/scores" || fail "the list of results was changed"
echo "installation: good"
