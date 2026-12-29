#!/usr/bin/env bash
# build_script.sh ROOT
# Tries ./build in a copy that lies in a folder with spaces and other letters in its name.
set -u
root=$1
work=$(mktemp -d "$PWD/build script.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
copy="$work/a b ü"
unset CXXFLAGS
export CMAKE_BUILD_TYPE=Debug  # compiles faster

fail() {
  printf 'FAILED: %s\n' "$1"
  [ -f "$work/log" ] && cat "$work/log"
  exit 1
}

# expect STATUS TEXT COMMAND...: the command ends with the status and its output contains the text.
expect() {
  local status=$1 text=$2 got
  shift 2
  printf 'expecting status %d and "%s"\n' "$status" "$text"
  "$@" >"$work/log" 2>&1
  got=$?
  [ $got -eq "$status" ] || fail "status $got instead of $status"
  [ -z "$text" ] || grep -qF -- "$text" "$work/log" || fail "the output does not contain: $text"
}

mkdir "$copy" || exit 1
# Without what earlier builds have left.
(cd "$root" && tar -cf - --exclude=./out --exclude='./*/build' --exclude=./.git .) | tar -xf - -C "$copy" || fail "no copy"
cd "$work" || exit 1

expect 0 'usage:' "$copy/build" help
expect 2 'there is no example "teapot"' "$copy/build" teapot
expect 2 'there is no example "triangle/"' "$copy/build" triangle/
expect 2 'stands alone' "$copy/build" clean triangle
expect 1 'g++ cmake make' /usr/bin/env PATH=/nowhere "$BASH" "$copy/build" triangle

# A compiler that does not find one of the libraries.
mkdir "$work/bin" || exit 1
cat >"$work/bin/poor" <<'POOR'
#!/usr/bin/env bash
case " $* " in
  *' -E '*) text=$(cat); case $text in *png.h*) exit 1 ;; esac; exit 0 ;;
esac
exec c++ "$@"
POOR
chmod +x "$work/bin/poor"
expect 1 'sudo apt install libpng-dev' /usr/bin/env "PATH=$work/bin:$PATH" CXX=poor "$copy/build" triangle
[ -e "$copy/out" ] && fail "something was built although a package is missing"

# After a configuration that failed the next call works.
cp "$copy/CMakeLists.txt" "$work/good"
echo 'message(FATAL_ERROR "on purpose")' >>"$copy/CMakeLists.txt"
expect 1 'the configuration failed' "$copy/build" triangle
cp "$work/good" "$copy/CMakeLists.txt"

# Options that the compiler does not know are not taken for missing packages.
expect 1 'no-such-option' /usr/bin/env CXXFLAGS=--no-such-option "$copy/build" triangle
grep -q 'missing packages' "$work/log" && fail "a wrong option is called a missing package"

# One broken example does not stop the others.
echo 'this is no C++' >>"$copy/rotating_cube/rotating_cube.cpp"
expect 1 'Failed: rotating_cube' "$copy/build" rotating_cube triangle
grep -q '1 of 2 examples built' "$work/log" || fail "no list at the end"
[ -x "$copy/triangle/build/triangle" ] || fail "triangle/build/triangle is missing"
[ -e "$copy/rotating_cube/build/rotating_cube" ] && fail "there is a program of the broken example"
expect 0 'triangle: ' "$copy/triangle/build/triangle" --help

# The folder can be moved.
mv "$copy" "$work/elsewhere"
copy=$work/elsewhere
expect 0 '1 of 1 examples built' "$copy/build" triangle

expect 0 '' "$copy/build" clean
grep -q 'CMAKE_BUILD_TYPE:STRING=Debug' "$copy/out/CMakeCache.txt" || fail "the build type is not used"
[ -e "$copy/triangle/build/triangle" ] && fail "clean has left the program"
touch "$copy/triangle/build-notes"
expect 0 '' "$copy/build" deepclean
[ -e "$copy/out" ] || [ -e "$copy/triangle/build" ] && fail "deepclean has left something"
[ -e "$copy/triangle/build-notes" ] || fail "deepclean has removed a file of somebody else"
exit 0
