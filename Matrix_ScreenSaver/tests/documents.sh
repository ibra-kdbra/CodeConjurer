#!/bin/sh
# Compares README and manual page with the program: documents.sh PROGRAM
#
# Blocks in the README that are marked as "console" start with a command after
# "$ ". Each is run, and must give exactly the text that follows it. Only spaces at
# the end of a line are left out in the README.
set -eu

name=matrix
program=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
project=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
failed=0

if locale -a 2>/dev/null | grep -i '^C\.utf-*8$' >/dev/null; then
    export LC_ALL=C.UTF-8
fi

for option in $("$program" --help | grep -o -- '--[a-z][a-z-]*' | sort -u); do
    if ! grep -- "\`[^\`]*$option" "$project/README.md" >/dev/null; then
        echo "documents.sh: $option is missing in README.md" >&2
        failed=1
    fi
    # The page writes a dash as \-.
    if ! sed 's/\\-/-/g' "$project/doc/$name.6" | grep -- "$option" >/dev/null; then
        echo "documents.sh: $option is missing in $name.6" >&2
        failed=1
    fi
done

mkdir "$work/bin"
ln -s "$program" "$work/bin/$name"
awk -v folder="$work" '
    /^```console$/ { inside = 1; next }
    /^```$/ && inside { inside = 0; next }
    inside && /^\$ / {
        ++count
        print substr($0, 3) >(folder "/" count ".command")
        printf "" >(folder "/" count ".expected")
        next
    }
    inside { print >(folder "/" count ".expected") }
' "$project/README.md"

blocks=0
while [ -e "$work/$((blocks + 1)).command" ]; do
    blocks=$((blocks + 1))
    (
        cd "$work"
        PATH="$work/bin:$PATH" sh "$blocks.command"
    ) 2>&1 | sed 's/ *$//' >"$work/$blocks.actual"
    if ! diff "$work/$blocks.expected" "$work/$blocks.actual" >"$work/difference"; then
        echo "documents.sh: README.md is wrong about: $(cat "$work/$blocks.command")" >&2
        cat "$work/difference" >&2
        failed=1
    fi
done
if [ "$blocks" -eq 0 ]; then
    echo "documents.sh: no commands found in README.md" >&2
    failed=1
fi

[ "$failed" -eq 0 ] && echo "documents.sh: ok, $blocks commands"
exit "$failed"
