#!/bin/sh
# The program as a user calls it: options, files, status, start and end of the window.
# Usage: program.sh GAME SCOUT MAPS ("-" instead of SCOUT if there is no window)
game=$1
scout=$2
maps=$3
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
failures=0

# expect STATUS TEXT COMMAND...: the status, and a part of the output of both streams
expect() {
    wanted=$1
    text=$2
    shift 2
    output=$("$@" 2>&1)
    status=$?
    case $output in
        *"$text"*) found=yes ;;
        *) found=no ;;
    esac
    if [ "$status" != "$wanted" ] || [ $found = no ]; then
        echo "FAILED: $*"
        echo "  status $status instead of $wanted, or '$text' is missing in:"
        echo "$output" | head -n 10
        failures=$((failures + 1))
    fi
}

expect 0 "--world WxH" "$game" --help
expect 0 "game 1." "$game" --version
expect 2 "unknown option --fast" "$game" --fast
expect 2 "needs --script" "$game" --headless
printf 'unit 100 100\nkey Ctrl+S\n' > "$work/save"
mkdir -p "$work/here/game.map"  # a folder is where the file should go
# shellcheck disable=SC2016
expect 1 "save:2: the map is not saved: " sh -c 'cd "$1" && exec "$2" --headless --script ../save' sh "$work/here" "$game"
expect 2 "No such file" "$game" --headless --script "$work/missing"
expect 2 "is a folder" "$game" --headless --script "$work"
printf 'print\n' > "$work/print"
expect 2 "No such file" "$game" --headless --script "$work/print" --map "$work/missing"
printf 'world 1000 1000\nunit 5 5\n' > "$work/wrong.map"
expect 2 "wrong.map:2: " "$game" --headless --script "$work/print" --map "$work/wrong.map"
expect 2 "units could be placed" "$game" --headless --script "$work/print" --world 200x200 --units 100
printf 'unit 100 100\nexpect 1 200 200\n' > "$work/expect"
expect 1 "expect:2: unit 1 was expected at 200.00 200.00, it is at 100.00 100.00" "$game" --headless --script "$work/expect"
if [ -e /dev/full ]; then
    for call in "--help" "--headless --script $work/print --units 5"; do
        # shellcheck disable=SC2086
        "$game" $call > /dev/full 2> "$work/errors"
        [ $? -eq 2 ] && grep -q "could not be written" "$work/errors" || { echo "FAILED: $call into a full disk"; failures=$((failures + 1)); }
    done
fi

# The same seed gives the same places.
"$game" --headless --script "$work/print" --units 50 --seed 3 > "$work/one"
"$game" --headless --script "$work/print" --units 50 --seed 3 > "$work/two"
"$game" --headless --script "$work/print" --units 50 --seed 4 > "$work/three"
cmp -s "$work/one" "$work/two" || { echo "FAILED: the same seed gives other places"; failures=$((failures + 1)); }
cmp -s "$work/one" "$work/three" && { echo "FAILED: another seed gives the same places"; failures=$((failures + 1)); }
[ "$(wc -l < "$work/one")" -eq 50 ] || { echo "FAILED: 50 units expected"; failures=$((failures + 1)); }

# All example maps can be used.
printf 'key Ctrl+A\ngo 900 500\nrest\nexpect-no-overlap\nexpect-state 1 resting\n' > "$work/all"
for map in "$maps"/*.map; do
    expect 0 "" "$game" --headless --script "$work/all" --map "$map"
done

# Ctrl+S writes the map that was opened.
printf 'unit 100 100\n' > "$work/own.map"
printf 'mouse move 500 500\nkey N\nkey Ctrl+S\n' > "$work/save"
expect 0 "" "$game" --headless --script "$work/save" --map "$work/own.map"
expect 0 "2 500.00 500.00 resting -" "$game" --headless --script "$work/print" --map "$work/own.map"

if [ "$scout" = - ]; then
    expect 1 "built without SDL2" "$game"
    printf 'picture %s/a.ppm\n' "$work" > "$work/picture"
    expect 2 "cannot make pictures" "$game" --headless --script "$work/picture"
else
    printf 'unit 100 100\npicture %s/a.ppm\n' "$work" > "$work/picture"
    expect 0 "" "$game" --headless --script "$work/picture" --size 300x200
    [ "$(head -c 11 "$work/a.ppm" | tr '\n' ' ')" = "P6 300 200 " ] || { echo "FAILED: the picture is wrong"; failures=$((failures + 1)); }
    printf 'unit 100 100\npicture %s/no/a.ppm\n' "$work" > "$work/picture"
    expect 2 "No such file" "$game" --headless --script "$work/picture"

    # No screen: a message and status 1 at once.
    expect 1 "there is no screen" env SDL_VIDEODRIVER=nothing timeout 10 "$game"
    expect 1 "there is no screen" env -u SDL_VIDEODRIVER -u DISPLAY -u WAYLAND_DISPLAY timeout 10 "$game"
    expect 1 "there is no screen" env -u SDL_VIDEODRIVER -u WAYLAND_DISPLAY DISPLAY=:987 timeout 10 "$game"

    # The window, with the driver of SDL that shows nothing.
    SDL_VIDEODRIVER=dummy
    export SDL_VIDEODRIVER
    printf 'unit 100 100\nselect 1\ngo 300 100\nrest\nexpect 1 300 100\nkey F1\nstep 5\nkey F1\nkey Escape\nkey Escape\n' > "$work/window"
    expect 0 "" timeout 20 "$game" --script "$work/window" --size 400x300
    printf 'unit 100 100\nexpect 1 5 5\nquit\n' > "$work/window"
    expect 1 "it is at 100.00 100.00" timeout 20 "$game" --script "$work/window" --size 400x300
    printf 'unit 100 100\nselect 7\n' > "$work/window"
    expect 2 "there is no unit 7" timeout 20 "$game" --script "$work/window" --size 400x300
    printf 'unit 700 500\nprint\nstep 1\nquit\n' > "$work/window"
    expect 0 "3 " timeout 20 "$scout" --script "$work/window" --size 400x300
    expect 0 "size" "$scout" --help
    for signal in INT TERM; do
        "$game" --units 20 --size 400x300 &
        process=$!
        sleep 1
        kill -s $signal $process
        wait $process
        status=$?
        [ $status -eq 0 ] || { echo "FAILED: status $status after SIG$signal"; failures=$((failures + 1)); }
    done
fi

[ $failures -eq 0 ] && echo "all calls of the program are right"
exit $failures
