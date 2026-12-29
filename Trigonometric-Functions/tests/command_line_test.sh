#!/bin/sh
# Tests of the finished program without a display. Usage: command_line_test.sh PROGRAM
program=$1
[ -x "$program" ] || { echo "usage: $0 PROGRAM"; exit 1; }
here=$(mktemp -d "${TMPDIR:-/tmp}/trig-cli-XXXXXX") || exit 1
trap 'rm -rf "$here"' EXIT
cd "$here" || exit 1
unset DISPLAY WAYLAND_DISPLAY
failures=0
fail() { echo "FAILED: $*"; failures=$((failures + 1)); }

# expect STATUS ARGUMENTS...: runs the program; output and messages are in the files out and err
expect() {
    wanted=$1
    shift
    "$program" "$@" >out 2>err </dev/null
    status=$?
    [ "$status" -eq "$wanted" ] || fail "status $status instead of $wanted: $*"
    if [ "$wanted" -ne 0 ]; then
        [ "$(wc -l <err)" -eq 1 ] || fail "not one line of message: $*"
        grep -q '^TrigonometricFunctions: ' err || fail "the message does not begin with the name of the program: $*"
    else
        [ -s err ] && fail "unexpected message: $* ($(cat err))"
    fi
}

png=yes
"$program" --render probe.png --size 64x64 2>err || { grep -q "without libpng" err && png=no; }

expect 0 --help
grep -q -- '--render FILE' out || fail "the help does not name --render"
expect 0 --version
grep -Eq '^TrigonometricFunctions [0-9]+\.[0-9]+\.[0-9]+$' out || fail "the version looks different"

# the table of the manual, also in other languages and from another directory
cat >wanted <<'END'
x,sin,acos
0,0,1.57079632679
0.5,0.479425538604,1.0471975512
1,0.841470984808,0
1.5,0.997494986604,
2,0.909297426826,
END
for language in C C.UTF-8 de_DE.UTF-8 nonsense; do
    LC_ALL=$language "$program" --table --functions sin,acos --x 0:2 --step 0.5 --format csv >out 2>err || fail "table with LC_ALL=$language"
    cmp -s out wanted || fail "the table is different with LC_ALL=$language"
done
expect 0 --table --functions all --x 0:1 --step 0.1
[ "$(wc -l <out)" -eq 12 ] || fail "0:1 with step 0.1 must have 11 rows"
expect 2 --table --x 0:1e9 --step 1
expect 0 --table --x 0:1 --step 1e-5 --functions none
[ "$(tail -n 1 out | tr -d ' ')" = 1 ] || fail "the last row of a long table"

# pictures
for file in a.svg a.ppm; do
    expect 0 --render $file --functions tan,atan --x -pi:pi --size 800x600
    [ -s $file ] || fail "$file is missing"
    cp $file first
    expect 0 --render $file --functions tan,atan --x -pi:pi --size 800x600
    cmp -s $file first || fail "$file is different the second time"
done
[ "$(head -c 15 a.ppm | tr '\n' ' ')" = "P6 800 600 255 " ] || fail "the head of the PPM file"
[ "$(wc -c <a.ppm)" -eq 1440015 ] || fail "the size of the PPM file"
"$program" --render - --format svg --functions tan,atan --x -pi:pi --size 800x600 >piped.svg || fail "picture on the standard output"
cmp -s a.svg piped.svg || fail "the standard output gets another picture"
if command -v xmllint >/dev/null; then
    for functions in none all sin,asin; do
        for animation in none trace circle; do
            expect 0 --render b.svg --functions $functions --unit degrees --animation $animation --time 2
            xmllint --noout b.svg || fail "the SVG file is not well-formed ($functions, $animation)"
        done
    done
fi
if [ $png = yes ]; then
    for size in 64x64 4000x100 100x4000; do
        expect 0 --render c.png --functions all --size $size
        # width and height are at the places 16 to 23 of a PNG file
        [ "$(od -An -tu1 -j16 -N8 c.png | awk '{print ($3 * 256 + $4) "x" ($7 * 256 + $8)}')" = $size ] || fail "the size of the PNG file ($size)"
    done
else
    expect 1 --render c.png
    [ -e c.png ] && fail "half a file without libpng"
fi

# files that cannot be written
expect 1 --render missing/directory/a.svg
grep -q "missing/directory/a.svg cannot be written" err || fail "the message does not name the file"
expect 2 --render .
expect 1 --render . --format svg
mkdir closed.svg
expect 1 --render closed.svg
echo old >keep.svg
expect 2 --render keep.svg --x 1:0
[ "$(cat keep.svg)" = old ] || fail "an old file was changed by a wrong call"
if [ -c /dev/full ]; then
    for arguments in "--render /dev/full --format svg" "--render /dev/full --format ppm"; do
        # shellcheck disable=SC2086
        expect 1 $arguments
        grep -q "/dev/full cannot be written" err || fail "no message with a full disk"
    done
    for arguments in --help --version --table "--render - --format svg"; do
        # shellcheck disable=SC2086
        "$program" $arguments >/dev/full 2>err
        status=$?
        [ $status -eq 1 ] || fail "status $status with a full disk: $arguments"
        grep -q "standard output cannot be written" err || fail "no message with a full disk: $arguments"
    done
fi
if [ "$(id -u)" -ne 0 ]; then
    mkdir locked && chmod 500 locked
    expect 1 --render locked/a.svg
    chmod 700 locked
fi
# a name with control characters does not reach the terminal
newline='
'
expect 1 --render "missing$(printf '\033')[31m${newline}x/a.svg"
grep -q "$(printf '\033')" err && fail "a control character in a message"

# a disk that is full from the first byte: the old file stays, a message comes
for kind in svg ppm; do
    echo old >full.$kind
    ( ulimit -f 0; "$program" --render full.$kind 2>&1; echo "status $?" ) | cat >full.log
    grep -q '^status 1$' full.log || fail "full disk, $kind: $(cat full.log)"
    grep -q "full.$kind cannot be written" full.log || fail "full disk, $kind: no message"
    [ "$(cat full.$kind)" = old ] || fail "full disk, $kind: the old file was changed"
done

# an interrupted program removes its temporary file
mkdir interrupted
"$program" --render interrupted/big.ppm --size 16000x16000 >/dev/null 2>&1 &
child=$!
tries=0
while [ -z "$(ls -A interrupted)" ] && [ $tries -lt 100 ]; do sleep 0.05 2>/dev/null || sleep 1; tries=$((tries + 1)); done
kill -TERM $child 2>/dev/null
wait $child 2>/dev/null
ls -A interrupted | grep -q '\.new$' && fail "a temporary file after an interrupt"
rm -rf interrupted

ls -A | grep -q '\.new$' && fail "a temporary file was left behind"

# a pipe that is closed early ends the program quietly
{
    "$program" --table --x 0:1 --step 1e-6 2>err
    echo $? >status
} | head -n 1 >/dev/null
[ "$(cat status)" -eq 1 ] || fail "status $(cat status) with a closed pipe"
[ -s err ] && fail "a message with a closed pipe: $(cat err)"

# without a display
expect 1
grep -Eq "no display.*--render|without a window.*--render" err || fail "the message without a display does not mention --render"

expect 2 picture.png
expect 2 --size 10x10
expect 2 --functions sinus

ln -s "$program" link
[ "$(./link --version)" = "$("$program" --version)" ] || fail "start through a link"

[ $failures -eq 0 ] && echo "ok" || { echo "$failures failures"; exit 1; }
