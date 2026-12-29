#!/usr/bin/env bash
# readme.sh ROOT PROGRAMS_TXT
# The table of keys in each README is what the program prints with --keys, and every file named exists.
set -u
root=$1
list=$2
failures=0

complain() {
  printf '%s\n' "$1"
  failures=$((failures + 1))
}

# Prints the block between ``` that follows the line "$2" in the file $1.
block_after() {
  awk -v title="$2" '
    $0 == title { wanted = 1; next }
    wanted && /^```/ { if (inside) exit; inside = 1; next }
    wanted && /^## / { exit }
    inside { print }' "$1"
}

check_links() {
  local file=$1 folder=${1%/*} target
  while IFS= read -r target; do
    case $target in
      http://* | https://* | '#'* | '') continue ;;
    esac
    [ -e "$folder/${target%%#*}" ] || complain "$file: there is no $target"
  done < <(grep -oE '\]\([^)]+\)|<img src="[^"]+"' "$file" | sed 's/^](//; s/)$//; s/^<img src="//; s/"$//')
  # Files in `code` marks. NAME stands for any example.
  while IFS= read -r target; do
    [ -e "$folder/$target" ] || [ -e "$folder/shaders/$target" ] || [ -e "$root/$target" ] || complain "$file: there is no $target"
  done < <(grep -oE '`[A-Za-z0-9_./]+\.(cpp|h|vert|frag|geom|tesc|tese|glsl|sh|cmake)`' "$file" | tr -d '`' | grep -v '^NAME/' | sort -u)
}

while read -r name program; do
  readme=$root/$name/README.md
  if [ ! -s "$readme" ]; then
    complain "$readme is missing"
    continue
  fi
  [ "$(head -n 1 "$readme")" = "# $name" ] || complain "$readme does not begin with its name"
  printed=$("$program" --keys) || complain "$name --keys failed"
  written=$(block_after "$readme" "## Keys")
  if [ "$printed" != "$written" ]; then
    complain "$readme: the keys are not those of the program:"
    diff <(printf '%s\n' "$written") <(printf '%s\n' "$printed")
  fi
  # The picture is made by a command in the text.
  grep -q -- "$name --render" "$readme" || complain "$readme does not say how its picture is made"
  grep -q "doc/$name\." "$readme" || complain "$readme does not show its picture"
  grep -q "^| \[$name\]($name/README.md)" "$root/README.md" || complain "README.md does not list $name"
  check_links "$readme"
done <"$list"
check_links "$root/README.md"

if [ $failures -gt 0 ]; then
  printf '%d complaints\n' "$failures"
  exit 1
fi
