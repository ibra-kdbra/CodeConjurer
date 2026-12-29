#!/usr/bin/env bash
# install.sh BUILD_DIR PROGRAMS_TXT
# Installs into an empty folder and starts the installed programs from the root folder.
set -u
build=$1
list=$2
work=$(mktemp -d "$PWD/install.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT

fail() {
  printf '%s\n' "$1"
  exit 1
}

DESTDIR=$work/root cmake --install "$build" --prefix /usr >"$work/log" 2>&1 || {
  cat "$work/log"
  fail "the installation failed"
}
[ -s "$work/root/usr/share/doc/opengl-examples/README.md" ] || fail "README.md is not installed"

cd / || exit 1
while read -r name _; do
  program=$work/root/usr/libexec/opengl-examples/$name
  [ -x "$program" ] || fail "$name is not installed"
  texts=$work/root/usr/share/doc/opengl-examples/$name
  [ -s "$texts/README.md" ] || fail "the text of $name is not installed"
  [ -n "$(ls "$texts/shaders")" ] || fail "the shaders of $name are not installed"
  "$program" --version >/dev/null || fail "$name --version failed"
done <"$list"

while read -r name _; do
  "$work/root/usr/libexec/opengl-examples/$name" --render "$work/$name.png" --size 64x36 --time 0.5 >"$work/log" 2>&1 || {
    cat "$work/log"
    grep -q 'cannot draw without a display' "$work/log" && exit 77  # there is no software renderer
    fail "the installed $name failed"
  }
  [ -s "$work/$name.png" ] || fail "$name wrote no picture"
done <"$list"
