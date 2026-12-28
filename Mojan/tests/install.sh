#!/bin/sh
# Building with make and all ways to install, in a copy of the sources.
# usage: install.sh SOURCE-DIRECTORY CMAKE BUILD-DIRECTORY
set -eu
source=$1 cmake=$2 build=$3
dir=$(mktemp -d "${TMPDIR:-/tmp}/mojan-install.XXXXXX")
trap 'rm -rf "$dir"' EXIT

fail() {
    echo "install: $1"
    exit 1
}

mkdir "$dir/src dir"
cp -R "$source/src" "$source/tests" "$source/Makefile" "$source/install.sh" "$source/mojan.1" \
    "$dir/src dir"
cd "$dir/src dir"
echo "licence text" >LICENSE

# make, in parallel, and again without anything to do
make -s -j2 CFLAGS=-O0 >/dev/null 2>"$dir/messages" || { cat "$dir/messages"; fail "make failed"; }
[ ! -s "$dir/messages" ] || { cat "$dir/messages"; fail "make gave warnings"; }
make -q CFLAGS=-O0 || fail "a second make finds something to do"
# a changed header leads to a new build of what uses it
touch src/utf8.h
if make -q CFLAGS=-O0; then fail "a changed header was not noticed"; fi
make -s CFLAGS=-O0

make -s install CFLAGS=-O0 PREFIX=/usr DESTDIR="$dir/dest dir"
[ "$("$dir/dest dir/usr/bin/mojan" --version)" = "mojan 1.0.0" ] || fail "make install: program"
[ -f "$dir/dest dir/usr/share/man/man1/mojan.1" ] || fail "make install: manual"
[ "$(cat "$dir/dest dir/usr/share/doc/mojan/LICENSE")" = "licence text" ] ||
    fail "make install: licence"
make -s uninstall PREFIX=/usr DESTDIR="$dir/dest dir"
[ -z "$(find "$dir/dest dir" -type f)" ] || fail "make uninstall left files"
make -s clean
[ ! -e build-make ] || fail "make clean left files"

# install.sh into a home directory that is still empty
HOME="$dir/new home"
PATH=/usr/bin:/bin
export HOME PATH
mkdir "$HOME"
cd /
CFLAGS=-O0 "$dir/src dir/install.sh" >"$dir/out"
grep -q "is not in PATH" "$dir/out" || fail "install.sh does not mention PATH"
[ "$("$HOME/.local/bin/mojan" --version)" = "mojan 1.0.0" ] || fail "install.sh: program"
CFLAGS=-O0 PATH="$HOME/.local/bin:$PATH" "$dir/src dir/install.sh" >"$dir/out"
[ "$(wc -l <"$dir/out")" -eq 1 ] || fail "install.sh talks about PATH without need"
# A failed build leaves the installed program working.
echo "#error broken" >>"$dir/src dir/src/main.c"
if CFLAGS=-O0 "$dir/src dir/install.sh" >"$dir/out" 2>&1; then fail "a failed build is reported"; fi
"$HOME/.local/bin/mojan" --version >/dev/null || fail "a failed installation broke the program"
"$dir/src dir/install.sh" --uninstall >/dev/null
[ -z "$(find "$HOME" -type f)" ] || fail "install.sh --uninstall left files"
if "$dir/src dir/install.sh" --wrong >/dev/null 2>&1; then fail "install.sh takes any option"; fi

DESTDIR="$dir/cmake dir" "$cmake" --install "$build" --prefix /usr >/dev/null
[ "$("$dir/cmake dir/usr/bin/mojan" --version)" = "mojan 1.0.0" ] || fail "cmake: program"
[ -f "$dir/cmake dir/usr/share/man/man1/mojan.1" ] || fail "cmake: manual"
echo "install: all checks passed"
