#!/bin/sh
# Builds a copy of the project with make, installs it into an empty folder, and
# removes it again.
set -eu

fail() {
    echo "install.sh: $1" >&2
    exit 1
}

name=matrix
make=${MAKE:-make}
project=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

# This can run below another make, whose settings are not meant for this one.
unset MAKEFLAGS MFLAGS MAKELEVEL MAKEOVERRIDES GNUMAKEFLAGS PREFIX DESTDIR 2>/dev/null || true
export LC_ALL=C

mkdir "$work/source"
cp -R "$project/Makefile" "$project/src" "$project/doc" "$work/source"
cd "$work/source"

"$make" >/dev/null || fail "make failed"
# A second time there is nothing to do.
if "$make" | grep -- "-o" >/dev/null; then
    fail "the second make compiled again"
fi

"$make" install "DESTDIR=$work/root" >/dev/null
installed=$(cd "$work/root" && find . ! -type d | LC_ALL=C sort)
expected="./usr/local/bin/$name
./usr/local/share/man/man6/$name.6"
[ "$installed" = "$expected" ] || fail "unexpected files: $installed"
[ ! -L "$work/root/usr/local/bin/$name" ] || fail "the program is a link"

# The installed program does not need the source.
mv "$work/source" "$work/moved"
[ "$("$work/root/usr/local/bin/$name" --print 40x10 --seed 1 | wc -l)" -eq 10 ] \
    || fail "the installed program does not work"

cd "$work/moved"
: >"$work/root/usr/local/bin/other"
"$make" uninstall "DESTDIR=$work/root" >/dev/null
[ -e "$work/root/usr/local/bin/other" ] || fail "uninstall removed a file of somebody else"
rm "$work/root/usr/local/bin/other"
"$make" uninstall "DESTDIR=$work/root" >/dev/null
[ -z "$(ls -A "$work/root")" ] || fail "uninstall left something"

# Over an older installation that is a link: the file it points to stays as it is.
# And while the installed program runs.
mkdir -p "$work/root/usr/local/bin"
echo old >"$work/elsewhere"
ln -s "$work/elsewhere" "$work/root/usr/local/bin/$name"
"$make" install "DESTDIR=$work/root" >/dev/null || fail "make install over a link failed"
[ "$(cat "$work/elsewhere")" = old ] || fail "make install has written through a link"
[ ! -L "$work/root/usr/local/bin/$name" ] || fail "the link is still there"
"$work/root/usr/local/bin/$name" --print 1000x1000 --frames 1000000000 >/dev/null &
running=$!
"$make" install "DESTDIR=$work/root" >/dev/null 2>&1 && installed=yes || installed=no
kill "$running"
wait "$running" 2>/dev/null || true
[ "$installed" = yes ] || fail "make install failed while the program was running"

# Another place, and make install without make before it.
"$make" clean >/dev/null
"$make" install "PREFIX=$work/my place" >/dev/null
[ -x "$work/my place/bin/$name" ] || fail "PREFIX has no effect"
"$make" uninstall "PREFIX=$work/my place" >/dev/null
[ -z "$(find "$work/my place" ! -type d)" ] || fail "uninstall left something below PREFIX"

echo "install.sh: ok"
